#pragma once
enum ds_launch { DS_DEFAULT, DS_JIT_SW, DS_JIT_GPU, DS_INTERP_SW, DS_INTERP_GPU };
extern enum ds_launch dsLaunch;

static inline const char *ds_launch_name(enum ds_launch mode) {
  switch (mode) {
    case DS_JIT_SW: return "jit-sw";
    case DS_JIT_GPU: return "jit-gpu";
    case DS_INTERP_SW: return "interp-sw";
    case DS_INTERP_GPU: return "interp-gpu";
    default: return "default";
  }
}
