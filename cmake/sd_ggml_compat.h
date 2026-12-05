// Compatibility shim for stable-diffusion.cpp 545fac4 against ggml releases that
// removed ggml_mul_mat_set_prec / ggml_flash_attn_ext_set_prec in favour of
// ggml_prec_set_acc(tensor, prec). Force-included into the stable-diffusion
// target only (see the top-level CMakeLists.txt).
#pragma once
#include "ggml.h"

static inline void ggml_mul_mat_set_prec(struct ggml_tensor * a, enum ggml_prec prec) {
    ggml_prec_set_acc(a, prec);
}

static inline void ggml_flash_attn_ext_set_prec(struct ggml_tensor * a, enum ggml_prec prec) {
    ggml_prec_set_acc(a, prec);
}
