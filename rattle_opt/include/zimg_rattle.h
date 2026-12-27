#ifndef ZIMG_RATTLE_H_
#define ZIMG_RATTLE_H_

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * All slice buffers must be non-null when len > 0 and have length >= len.
 * Output planes (dr, dg, db) must not overlap input planes or each other.
 */
void zimg_rattle_arib_b67_fwd_base(
    const float *sr, size_t sr_len,
    const float *sg, size_t sg_len,
    const float *sb, size_t sb_len,
    float *dr, size_t dr_len,
    float *dg, size_t dg_len,
    float *db, size_t db_len,
    float kr, float kg, float kb, float scale);

void zimg_rattle_arib_b67_fwd_opt(
    const float *sr, size_t sr_len,
    const float *sg, size_t sg_len,
    const float *sb, size_t sb_len,
    float *dr, size_t dr_len,
    float *dg, size_t dg_len,
    float *db, size_t db_len,
    float kr, float kg, float kb, float scale);

void zimg_rattle_arib_b67_inv_base(
    const float *sr, size_t sr_len,
    const float *sg, size_t sg_len,
    const float *sb, size_t sb_len,
    float *dr, size_t dr_len,
    float *dg, size_t dg_len,
    float *db, size_t db_len,
    float kr, float kg, float kb, float scale);

void zimg_rattle_arib_b67_inv_opt(
    const float *sr, size_t sr_len,
    const float *sg, size_t sg_len,
    const float *sb, size_t sb_len,
    float *dr, size_t dr_len,
    float *dg, size_t dg_len,
    float *db, size_t db_len,
    float kr, float kg, float kb, float scale);

#ifdef __cplusplus
}
#endif

#endif /* ZIMG_RATTLE_H_ */
