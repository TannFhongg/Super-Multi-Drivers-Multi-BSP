/**
 * @file mdrv/version.h
 * @brief Library version (SemVer 2.0.0) and API version macros.
 */
#ifndef MDRV_VERSION_H
#define MDRV_VERSION_H

/** @brief Major version; incremented on incompatible API/ABI changes. */
#define MDRV_VERSION_MAJOR 0
/** @brief Minor version; incremented on backward-compatible additions. */
#define MDRV_VERSION_MINOR 1
/** @brief Patch version; incremented on backward-compatible fixes. */
#define MDRV_VERSION_PATCH 0

/** @brief Version string literal, e.g. `"0.1.0"`. */
#define MDRV_VERSION_STRING "0.1.0"

/** @brief Numeric version for compile-time comparisons: (major*10000+minor*100+patch). */
#define MDRV_VERSION_NUM (MDRV_VERSION_MAJOR * 10000 + MDRV_VERSION_MINOR * 100 + MDRV_VERSION_PATCH)

#endif /* MDRV_VERSION_H */
