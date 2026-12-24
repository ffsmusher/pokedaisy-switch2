#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum random_option {
    R_WILD, R_TRAINERS, R_STRENGTH, R_NO_LEGENDS, R_UNIQUE, R_TYPE,
    R_STATS, R_ABILITIES, R_WILD_LEVEL, R_TRAIN_LEVEL, R_STARTERS, R_OPTION_COUNT
};
struct random_options { int value[R_OPTION_COUNT]; uint32_t seed; };
bool random_copy(const char *path, int genHint, const struct random_options *options,
                 char *result, size_t capacity);
#ifdef __cplusplus
}
#endif
