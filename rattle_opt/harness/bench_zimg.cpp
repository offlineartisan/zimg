#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <vector>

#include "colorspace/colorspace.h"
#include "common/align.h"
#include "common/cpuinfo.h"
#include "common/pixel.h"
#include "graphengine/filter.h"

static double now_sec()
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static uint64_t fnv1a_bytes(const void *data, size_t n)
{
	const uint8_t *p = static_cast<const uint8_t *>(data);
	uint64_t h = 14695981039346656037ULL;
	for (size_t i = 0; i < n; ++i) {
		h ^= p[i];
		h *= 1099511628211ULL;
	}
	return h;
}

static double median(std::vector<double> &v)
{
	std::sort(v.begin(), v.end());
	size_t n = v.size();
	return (n & 1) ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

static int ulp_diff_f32(float a, float b)
{
	if (std::isnan(a) && std::isnan(b))
		return 0;
	if (a == b)
		return 0;
	if (!std::isfinite(a) || !std::isfinite(b))
		return 0x7fffffff;
	int32_t ia, ib;
	std::memcpy(&ia, &a, sizeof(ia));
	std::memcpy(&ib, &b, sizeof(ib));
	if (ia < 0) ia = static_cast<int32_t>(0x80000000U - static_cast<uint32_t>(ia));
	if (ib < 0) ib = static_cast<int32_t>(0x80000000U - static_cast<uint32_t>(ib));
	return std::abs(ia - ib);
}

static void ref_b67_fwd_f64(const float *r_in, const float *g_in, const float *b_in,
                            float *r_out, float *g_out, float *b_out,
                            unsigned n, double kr, double kg, double kb, double scale)
{
	constexpr double A = 0.17883277;
	constexpr double B = 0.28466892;
	constexpr double C = 0.55991073;
	constexpr double gamma = 1.2;

	auto oetf = [](double x) -> double {
		x = std::max(x, 0.0);
		if (x <= 1.0 / 12.0)
			return std::sqrt(3.0 * x);
		return A * std::log(12.0 * x - B) + C;
	};

	for (unsigned i = 0; i < n; ++i) {
		double r = static_cast<double>(r_in[i]) * scale;
		double g = static_cast<double>(g_in[i]) * scale;
		double b = static_cast<double>(b_in[i]) * scale;
		double yd = std::max(kr * r + kg * g + kb * b, static_cast<double>(FLT_MIN));
		double ys_inv = std::pow(yd, (1.0 - gamma) / gamma);
		r_out[i] = static_cast<float>(oetf(r * ys_inv));
		g_out[i] = static_cast<float>(oetf(g * ys_inv));
		b_out[i] = static_cast<float>(oetf(b * ys_inv));
	}
}

static void ref_b67_inv_f64(const float *r_in, const float *g_in, const float *b_in,
                            float *r_out, float *g_out, float *b_out,
                            unsigned n, double kr, double kg, double kb, double scale)
{
	constexpr double A = 0.17883277;
	constexpr double B = 0.28466892;
	constexpr double C = 0.55991073;
	constexpr double gamma = 1.2;

	auto inv_oetf = [](double x) -> double {
		x = std::max(x, 0.0);
		if (x <= 0.5)
			return (x * x) * (1.0 / 3.0);
		return (std::exp((x - C) / A) + B) / 12.0;
	};

	for (unsigned i = 0; i < n; ++i) {
		double r = inv_oetf(static_cast<double>(r_in[i]));
		double g = inv_oetf(static_cast<double>(g_in[i]));
		double b = inv_oetf(static_cast<double>(b_in[i]));
		double ys = std::max(kr * r + kg * g + kb * b, static_cast<double>(FLT_MIN));
		ys = std::pow(ys, gamma - 1.0);
		r_out[i] = static_cast<float>(r * ys * scale);
		g_out[i] = static_cast<float>(g * ys * scale);
		b_out[i] = static_cast<float>(b * ys * scale);
	}
}

static void run_filter(const graphengine::Filter *filter,
                       const std::vector<const float *> &src_ptrs,
                       const std::vector<float *> &dst_ptrs,
                       unsigned w, unsigned h)
{
	graphengine::BufferDescriptor in_desc[3], out_desc[3];
	for (int p = 0; p < 3; ++p) {
		in_desc[p] = { const_cast<float *>(src_ptrs[p]), static_cast<ptrdiff_t>(w * sizeof(float)), graphengine::BUFFER_MAX };
		out_desc[p] = { dst_ptrs[p], static_cast<ptrdiff_t>(w * sizeof(float)), graphengine::BUFFER_MAX };
	}
	for (unsigned y = 0; y < h; ++y) {
		filter->process(in_desc, out_desc, y, 0, w, nullptr, nullptr);
	}
}

static void fill_inputs(std::vector<float> &r, std::vector<float> &g, std::vector<float> &b, unsigned n, bool is_inv)
{
	uint32_t s = 0x12345678U;
	auto next_u = [&]() -> float {
		s ^= s << 13;
		s ^= s >> 17;
		s ^= s << 5;
		return static_cast<float>(s) / 4294967296.0f;
	};
	for (unsigned i = 0; i < n; ++i) {
		if (is_inv) {
			// HLG signal in [-0.05, 1.05]
			r[i] = next_u() * 1.1f - 0.05f;
			g[i] = next_u() * 1.1f - 0.05f;
			b[i] = next_u() * 1.1f - 0.05f;
		} else {
			// Linear light in [-0.1, 10.0] (mix of shadows, midtones, HDR peaks)
			float u0 = next_u(), u1 = next_u(), u2 = next_u();
			r[i] = (i % 17 == 0) ? -0.05f * u0 : (u0 * u0 * 10.0f);
			g[i] = (i % 19 == 0) ? 0.0f : (u1 * u1 * 10.0f);
			b[i] = (i % 23 == 0) ? 0.01f * u2 : (u2 * u2 * 10.0f);
		}
	}
}

static void bench_one(const char *label, unsigned w, unsigned h, bool is_inv,
                      zimg::CPUClass cpu_a, const char *name_a,
                      zimg::CPUClass cpu_b, const char *name_b,
                      int rounds)
{
	using namespace zimg::colorspace;
	ColorspaceDefinition lin{ MatrixCoefficients::RGB, TransferCharacteristics::LINEAR, ColorPrimaries::REC_2020 };
	ColorspaceDefinition hlg{ MatrixCoefficients::RGB, TransferCharacteristics::ARIB_B67, ColorPrimaries::REC_2020 };
	ColorspaceDefinition csp_in = is_inv ? hlg : lin;
	ColorspaceDefinition csp_out = is_inv ? lin : hlg;

	auto f_a = ColorspaceConversion{ w, h }.set_csp_in(csp_in).set_csp_out(csp_out).set_peak_luminance(1000.0).set_cpu(cpu_a).create();
	auto f_b = ColorspaceConversion{ w, h }.set_csp_in(csp_in).set_csp_out(csp_out).set_peak_luminance(1000.0).set_cpu(cpu_b).create();

	const unsigned n = w * h;
	alignas(64) static std::vector<float> dummy;
	(void)dummy;

	auto alloc_buf = [&](unsigned sz) {
		float *p = nullptr;
		if (posix_memalign(reinterpret_cast<void **>(&p), 64, sz * sizeof(float)) != 0)
			abort();
		return p;
	};

	std::vector<float> tmp0(n), tmp1(n), tmp2(n);
	fill_inputs(tmp0, tmp1, tmp2, n, is_inv);

	float *sr = alloc_buf(n), *sg = alloc_buf(n), *sb = alloc_buf(n);
	float *dar = alloc_buf(n), *dag = alloc_buf(n), *dab = alloc_buf(n);
	float *dbr = alloc_buf(n), *dbg = alloc_buf(n), *dbb = alloc_buf(n);
	float *drr = alloc_buf(n), *drg = alloc_buf(n), *drb = alloc_buf(n);
	std::memcpy(sr, tmp0.data(), n * sizeof(float));
	std::memcpy(sg, tmp1.data(), n * sizeof(float));
	std::memcpy(sb, tmp2.data(), n * sizeof(float));

	std::vector<const float *> src_ptrs = { sr, sg, sb };
	std::vector<float *> da_ptrs = { dar, dag, dab };
	std::vector<float *> db_ptrs = { dbr, dbg, dbb };

	// Warmup
	for (int i = 0; i < 3; ++i) {
		run_filter(f_a.get(), src_ptrs, da_ptrs, w, h);
		run_filter(f_b.get(), src_ptrs, db_ptrs, w, h);
	}

	// Accuracy vs CPUClass::NONE and f64 reference
	constexpr double KR_2020 = 0.2627;
	constexpr double KG_2020 = 0.6780;
	constexpr double KB_2020 = 0.0593;
	if (is_inv)
		ref_b67_inv_f64(sr, sg, sb, drr, drg, drb, n, KR_2020, KG_2020, KB_2020, 1.0);
	else
		ref_b67_fwd_f64(sr, sg, sb, drr, drg, drb, n, KR_2020, KG_2020, KB_2020, 1.0);

	int max_ulp_ab = 0, max_ulp_bf64 = 0, max_ulp_af64 = 0;
	double max_abs_ab = 0.0, sse_ab = 0.0, sig_a = 0.0;
	for (unsigned i = 0; i < n; ++i) {
		for (int p = 0; p < 3; ++p) {
			float va = da_ptrs[p][i];
			float vb = db_ptrs[p][i];
			float vr = (p == 0 ? drr : (p == 1 ? drg : drb))[i];
			int uab = ulp_diff_f32(va, vb);
			int ubf = ulp_diff_f32(vb, vr);
			int uaf = ulp_diff_f32(va, vr);
			if (uab > max_ulp_ab) max_ulp_ab = uab;
			if (ubf > max_ulp_bf64) max_ulp_bf64 = ubf;
			if (uaf > max_ulp_af64) max_ulp_af64 = uaf;
			double d = static_cast<double>(vb) - static_cast<double>(va);
			if (std::abs(d) > max_abs_ab) max_abs_ab = std::abs(d);
			sse_ab += d * d;
			sig_a += static_cast<double>(va) * static_cast<double>(va);
		}
	}
	double snr_db = (sse_ab == 0.0) ? 999.0 : 10.0 * std::log10(sig_a / sse_ab);

	// Interleaved timing
	std::vector<double> ta, tb;
	for (int r = 0; r < rounds; ++r) {
		if ((r & 1) == 0) {
			double t0 = now_sec();
			run_filter(f_a.get(), src_ptrs, da_ptrs, w, h);
			double t1 = now_sec();
			run_filter(f_b.get(), src_ptrs, db_ptrs, w, h);
			double t2 = now_sec();
			ta.push_back((t1 - t0) * 1e3);
			tb.push_back((t2 - t1) * 1e3);
		} else {
			double t0 = now_sec();
			run_filter(f_b.get(), src_ptrs, db_ptrs, w, h);
			double t1 = now_sec();
			run_filter(f_a.get(), src_ptrs, da_ptrs, w, h);
			double t2 = now_sec();
			tb.push_back((t1 - t0) * 1e3);
			ta.push_back((t2 - t1) * 1e3);
		}
	}
	double ma = median(ta);
	double mb = median(tb);
	uint64_t ha = fnv1a_bytes(dar, n * sizeof(float)) ^ fnv1a_bytes(dag, n * sizeof(float)) ^ fnv1a_bytes(dab, n * sizeof(float));
	uint64_t hb = fnv1a_bytes(dbr, n * sizeof(float)) ^ fnv1a_bytes(dbg, n * sizeof(float)) ^ fnv1a_bytes(dbb, n * sizeof(float));

	printf("%-22s %ux%u | %s: %.3f ms (0x%016llx) | %s: %.3f ms (0x%016llx) | speedup: %.2fx | maxULP(B vs A)=%d maxULP(B vs f64)=%d maxULP(A vs f64)=%d maxAbs=%.3e SNR=%.2f dB\n",
	       label, w, h,
	       name_a, ma, static_cast<unsigned long long>(ha),
	       name_b, mb, static_cast<unsigned long long>(hb),
	       ma / mb,
	       max_ulp_ab, max_ulp_bf64, max_ulp_af64, max_abs_ab, snr_db);

	free(sr); free(sg); free(sb);
	free(dar); free(dag); free(dab);
	free(dbr); free(dbg); free(dbb);
	free(drr); free(drg); free(drb);
}

int main()
{
	const int rounds = 25;
	bench_one("b67_fwd_1080p", 1920, 1080, false, zimg::CPUClass::NONE, "NONE", zimg::CPUClass::X86_AVX2, "AVX2", rounds);
	bench_one("b67_inv_1080p", 1920, 1080, true,  zimg::CPUClass::NONE, "NONE", zimg::CPUClass::X86_AVX2, "AVX2", rounds);
	bench_one("b67_fwd_4k",    3840, 2160, false, zimg::CPUClass::NONE, "NONE", zimg::CPUClass::X86_AVX2, "AVX2", rounds);
	bench_one("b67_inv_4k",    3840, 2160, true,  zimg::CPUClass::NONE, "NONE", zimg::CPUClass::X86_AVX2, "AVX2", rounds);
	bench_one("b67_fwd_auto",  1920, 1080, false, zimg::CPUClass::NONE, "NONE", zimg::CPUClass::AUTO,     "AUTO", rounds);
	bench_one("b67_inv_auto",  1920, 1080, true,  zimg::CPUClass::NONE, "NONE", zimg::CPUClass::AUTO,     "AUTO", rounds);
	// Tail alignment check (non-multiple of 8)
	bench_one("b67_fwd_odd",   645,  17,   false, zimg::CPUClass::NONE, "NONE", zimg::CPUClass::X86_AVX2, "AVX2", 5);
	bench_one("b67_inv_odd",   645,  17,   true,  zimg::CPUClass::NONE, "NONE", zimg::CPUClass::X86_AVX2, "AVX2", 5);
	return 0;
}
