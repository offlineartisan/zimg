#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

#include "colorspace/colorspace.h"
#include "common/cpuinfo.h"
#include "graphengine/filter.h"
#include "zimg_rattle.h"

static double now_sec()
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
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

static void run_zimg(const graphengine::Filter *filter, const float *sr, const float *sg, const float *sb,
                     float *dr, float *dg, float *db, unsigned w, unsigned h)
{
	graphengine::BufferDescriptor in_desc[3], out_desc[3];
	const float *sp[3] = { sr, sg, sb };
	float *dp[3] = { dr, dg, db };
	for (int p = 0; p < 3; ++p) {
		in_desc[p] = { const_cast<float *>(sp[p]), static_cast<ptrdiff_t>(w * sizeof(float)), graphengine::BUFFER_MAX };
		out_desc[p] = { dp[p], static_cast<ptrdiff_t>(w * sizeof(float)), graphengine::BUFFER_MAX };
	}
	for (unsigned y = 0; y < h; ++y)
		filter->process(in_desc, out_desc, y, 0, w, nullptr, nullptr);
}

int main()
{
	const unsigned w = 1920, h = 1080, n = w * h;
	const float kr = static_cast<float>(0.2627);
	const float kg = static_cast<float>(0.6780);
	const float kb = static_cast<float>(0.0593);
	const float scale = 1.0f;

	std::vector<float> sr(n), sg(n), sb(n);
	std::vector<float> c_r(n), c_g(n), c_b(n);
	std::vector<float> rb_r(n), rb_g(n), rb_b(n);
	std::vector<float> ro_r(n), ro_g(n), ro_b(n);

	uint32_t s = 0x12345678U;
	auto next_u = [&]() -> float {
		s ^= s << 13; s ^= s >> 17; s ^= s << 5;
		return static_cast<float>(s) / 4294967296.0f;
	};

	for (int is_inv = 0; is_inv <= 1; ++is_inv) {
		for (unsigned i = 0; i < n; ++i) {
			if (is_inv) {
				sr[i] = next_u() * 1.1f - 0.05f;
				sg[i] = next_u() * 1.1f - 0.05f;
				sb[i] = next_u() * 1.1f - 0.05f;
			} else {
				float u0 = next_u(), u1 = next_u(), u2 = next_u();
				sr[i] = (i % 17 == 0) ? -0.05f * u0 : (u0 * u0 * 10.0f);
				sg[i] = (i % 19 == 0) ? 0.0f : (u1 * u1 * 10.0f);
				sb[i] = (i % 23 == 0) ? 0.01f * u2 : (u2 * u2 * 10.0f);
			}
		}

		using namespace zimg::colorspace;
		ColorspaceDefinition lin{ MatrixCoefficients::RGB, TransferCharacteristics::LINEAR, ColorPrimaries::REC_2020 };
		ColorspaceDefinition hlg{ MatrixCoefficients::RGB, TransferCharacteristics::ARIB_B67, ColorPrimaries::REC_2020 };
		auto fc = ColorspaceConversion{ w, h }
			.set_csp_in(is_inv ? hlg : lin)
			.set_csp_out(is_inv ? lin : hlg)
			.set_peak_luminance(1000.0)
			.set_cpu(zimg::CPUClass::NONE)
			.create();

		run_zimg(fc.get(), sr.data(), sg.data(), sb.data(), c_r.data(), c_g.data(), c_b.data(), w, h);
		if (is_inv) {
			zimg_rattle_arib_b67_inv_base(sr.data(), n, sg.data(), n, sb.data(), n, rb_r.data(), n, rb_g.data(), n, rb_b.data(), n, kr, kg, kb, scale);
			zimg_rattle_arib_b67_inv_opt(sr.data(), n, sg.data(), n, sb.data(), n, ro_r.data(), n, ro_g.data(), n, ro_b.data(), n, kr, kg, kb, scale);
		} else {
			zimg_rattle_arib_b67_fwd_base(sr.data(), n, sg.data(), n, sb.data(), n, rb_r.data(), n, rb_g.data(), n, rb_b.data(), n, kr, kg, kb, scale);
			zimg_rattle_arib_b67_fwd_opt(sr.data(), n, sg.data(), n, sb.data(), n, ro_r.data(), n, ro_g.data(), n, ro_b.data(), n, kr, kg, kb, scale);
		}

		int max_ulp_bo = 0, max_ulp_co = 0;
		double sse = 0.0, sig = 0.0, max_abs = 0.0;
		for (unsigned i = 0; i < n; ++i) {
			auto chk = [&](float vc, float vb, float vo) {
				int ubo = ulp_diff_f32(vb, vo);
				int uco = ulp_diff_f32(vc, vo);
				if (ubo > max_ulp_bo) max_ulp_bo = ubo;
				if (uco > max_ulp_co) max_ulp_co = uco;
				double d = static_cast<double>(vo) - static_cast<double>(vc);
				if (std::abs(d) > max_abs) max_abs = std::abs(d);
				sse += d * d;
				sig += static_cast<double>(vc) * static_cast<double>(vc);
			};
			chk(c_r[i], rb_r[i], ro_r[i]);
			chk(c_g[i], rb_g[i], ro_g[i]);
			chk(c_b[i], rb_b[i], ro_b[i]);
		}
		double snr = (sse == 0.0) ? 999.0 : 10.0 * std::log10(sig / sse);

		std::vector<double> tc, trb, tro;
		for (int r = 0; r < 21; ++r) {
			double t0 = now_sec();
			run_zimg(fc.get(), sr.data(), sg.data(), sb.data(), c_r.data(), c_g.data(), c_b.data(), w, h);
			double t1 = now_sec();
			if (is_inv)
				zimg_rattle_arib_b67_inv_base(sr.data(), n, sg.data(), n, sb.data(), n, rb_r.data(), n, rb_g.data(), n, rb_b.data(), n, kr, kg, kb, scale);
			else
				zimg_rattle_arib_b67_fwd_base(sr.data(), n, sg.data(), n, sb.data(), n, rb_r.data(), n, rb_g.data(), n, rb_b.data(), n, kr, kg, kb, scale);
			double t2 = now_sec();
			if (is_inv)
				zimg_rattle_arib_b67_inv_opt(sr.data(), n, sg.data(), n, sb.data(), n, ro_r.data(), n, ro_g.data(), n, ro_b.data(), n, kr, kg, kb, scale);
			else
				zimg_rattle_arib_b67_fwd_opt(sr.data(), n, sg.data(), n, sb.data(), n, ro_r.data(), n, ro_g.data(), n, ro_b.data(), n, kr, kg, kb, scale);
			double t3 = now_sec();
			tc.push_back((t1 - t0) * 1e3);
			trb.push_back((t2 - t1) * 1e3);
			tro.push_back((t3 - t2) * 1e3);
		}
		printf("%s 1080p | zimg-C: %.3f ms | rattle-base: %.3f ms | rattle-opt: %.3f ms | vs C: %.2fx | maxULP(base vs opt)=%d maxULP(C vs opt)=%d maxAbs=%.3e SNR=%.2f dB\n",
		       is_inv ? "INV" : "FWD", median(tc), median(trb), median(tro), median(tc) / median(tro),
		       max_ulp_bo, max_ulp_co, max_abs, snr);
		if (max_ulp_bo != 0) {
			fprintf(stderr, "FAIL: rattle-base vs rattle-opt differed!\n");
			return 1;
		}
	}
	return 0;
}
