// Compiles Niantic SPZ + zstd decompress into WorldLabsSplat.
// Compress APIs are stubbed — we only need loadSpz at runtime.

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4244)
#pragma warning(disable : 4267)
#pragma warning(disable : 4996)
#pragma warning(disable : 4100)
#pragma warning(disable : 4127)
#pragma warning(disable : 4005)
#endif

#ifdef LIKELY
#undef LIKELY
#endif
#ifdef UNLIKELY
#undef UNLIKELY
#endif

#define ZSTD_DISABLE_ASM 1

extern "C" {
#include "zstddeclib.c"
}

#include "zstd.h"

// zstddeclib is decompress-only; load-spz.cc still references compress symbols for saveSpz.
extern "C" {
size_t ZSTD_compressBound(size_t srcSize)
{
	(void)srcSize;
	return ZSTD_CONTENTSIZE_ERROR;
}

ZSTD_CCtx* ZSTD_createCCtx(void)
{
	return nullptr;
}

size_t ZSTD_freeCCtx(ZSTD_CCtx* cctx)
{
	(void)cctx;
	return 0;
}

size_t ZSTD_CCtx_setParameter(ZSTD_CCtx* cctx, ZSTD_cParameter param, int value)
{
	(void)cctx;
	(void)param;
	(void)value;
	return (size_t)-ZSTD_error_GENERIC;
}

size_t ZSTD_compress2(ZSTD_CCtx* cctx, void* dst, size_t dstCapacity, const void* src, size_t srcSize)
{
	(void)cctx;
	(void)dst;
	(void)dstCapacity;
	(void)src;
	(void)srcSize;
	return (size_t)-ZSTD_error_GENERIC;
}
}

#include "splat-c-types.cc"
#include "splat-types.cc"
#include "load-spz.cc"

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

THIRD_PARTY_INCLUDES_END
