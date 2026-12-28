/*
 *  Interface between SystemVerilog and C, see 1800-2023 annex H
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef INCLUDED_SVDPI
#define INCLUDED_SVDPI

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The functions below are part of the simulator */

#ifndef SVDPI_FUNC
#if defined(_WIN32) || defined(__CYGWIN__)
#define SVDPI_FUNC __declspec(dllimport)
#else
#define SVDPI_FUNC
#endif
#endif

/* Can be placed before the functions which are called from SystemVerilog,
   this is only necessary if others in the library are exported too or it
   is compiled with hidden symbols */

#ifndef DPI_DLLESPEC
#if defined(_WIN32) || defined(__CYGWIN__)
#define DPI_DLLESPEC __declspec(dllexport)
#elif defined(__GNUC__)
#define DPI_DLLESPEC __attribute__((visibility("default")))
#else
#define DPI_DLLESPEC
#endif
#endif

#ifndef DPI_EXTERN
#define DPI_EXTERN
#endif

/* Values of a scalar */

#define sv_0 0
#define sv_1 1
#define sv_z 2
#define sv_x 3

typedef uint8_t svScalar;
typedef svScalar svBit;
typedef svScalar svLogic;

/* Vectors are arrays with 32 bits in each word where the first has the least
   significant ones.  In a four-state vector the unknown bits are set in the
   second word: this is the same type as in vpi_user.h. */

#ifndef VPI_VECVAL
#define VPI_VECVAL
typedef struct t_vpi_vecval {
   uint32_t aval;
   uint32_t bval;
} s_vpi_vecval, *p_vpi_vecval;
#endif

typedef uint32_t svBitVecVal;
typedef s_vpi_vecval svLogicVecVal;

/* Number of words in a vector */
#define SV_PACKED_DATA_NELEMS(WIDTH) (((WIDTH) + 31) >> 5)

/* The lowest N bits of a word */
#define SV_MASK(N) ((N) >= 32 ? 0xffffffffu : (1u << (N)) - 1u)

/* Value of the lowest N bits without the bits above it, or with a copy of
   the sign bit there */
#define SV_GET_UNSIGNED_BITS(VALUE, N) ((uint32_t)(VALUE) & SV_MASK(N))
#define SV_GET_SIGNED_BITS(VALUE, N)                                      \
   ((int32_t)((((uint32_t)(VALUE) >> ((N) - 1)) & 1u)                     \
              ? ((uint32_t)(VALUE) | ~SV_MASK(N))                         \
              : SV_GET_UNSIGNED_BITS(VALUE, N)))

typedef void *svScope;
typedef void *svOpenArrayHandle;

SVDPI_FUNC const char *svDpiVersion(void);

/* Access to one bit */

SVDPI_FUNC svBit svGetBitselBit(const svBitVecVal *s, int i);
SVDPI_FUNC svLogic svGetBitselLogic(const svLogicVecVal *s, int i);
SVDPI_FUNC void svPutBitselBit(svBitVecVal *d, int i, svBit s);
SVDPI_FUNC void svPutBitselLogic(svLogicVecVal *d, int i, svLogic s);

/* Access to w bits starting from bit i, where w is 32 or less */

SVDPI_FUNC void svGetPartselBit(svBitVecVal *d, const svBitVecVal *s, int i,
                                int w);
SVDPI_FUNC void svGetPartselLogic(svLogicVecVal *d, const svLogicVecVal *s,
                                  int i, int w);
SVDPI_FUNC void svPutPartselBit(svBitVecVal *d, const svBitVecVal s, int i,
                                int w);
SVDPI_FUNC void svPutPartselLogic(svLogicVecVal *d, const svLogicVecVal s,
                                  int i, int w);

/* Open arrays: dimension zero has the bits of the elements and dimension
   one is that of the array */

SVDPI_FUNC int svLeft(const svOpenArrayHandle h, int d);
SVDPI_FUNC int svRight(const svOpenArrayHandle h, int d);
SVDPI_FUNC int svLow(const svOpenArrayHandle h, int d);
SVDPI_FUNC int svHigh(const svOpenArrayHandle h, int d);
SVDPI_FUNC int svIncrement(const svOpenArrayHandle h, int d);
SVDPI_FUNC int svSize(const svOpenArrayHandle h, int d);
SVDPI_FUNC int svDimensions(const svOpenArrayHandle h);

/* The elements have the same representation as in a C array, the first one
   is that with the lowest index */

SVDPI_FUNC void *svGetArrayPtr(const svOpenArrayHandle h);
SVDPI_FUNC int svSizeOfArray(const svOpenArrayHandle h);
SVDPI_FUNC void *svGetArrElemPtr(const svOpenArrayHandle h, int indx1, ...);
SVDPI_FUNC void *svGetArrElemPtr1(const svOpenArrayHandle h, int indx1);

SVDPI_FUNC svBit svGetBitArrElem(const svOpenArrayHandle s, int indx1, ...);
SVDPI_FUNC svBit svGetBitArrElem1(const svOpenArrayHandle s, int indx1);
SVDPI_FUNC svLogic svGetLogicArrElem(const svOpenArrayHandle s, int indx1,
                                     ...);
SVDPI_FUNC svLogic svGetLogicArrElem1(const svOpenArrayHandle s, int indx1);
SVDPI_FUNC void svPutBitArrElem(const svOpenArrayHandle d, svBit value,
                                int indx1, ...);
SVDPI_FUNC void svPutBitArrElem1(const svOpenArrayHandle d, svBit value,
                                 int indx1);
SVDPI_FUNC void svPutLogicArrElem(const svOpenArrayHandle d, svLogic value,
                                  int indx1, ...);
SVDPI_FUNC void svPutLogicArrElem1(const svOpenArrayHandle d, svLogic value,
                                   int indx1);

SVDPI_FUNC void svGetBitArrElemVecVal(svBitVecVal *d,
                                      const svOpenArrayHandle s, int indx1,
                                      ...);
SVDPI_FUNC void svGetBitArrElem1VecVal(svBitVecVal *d,
                                       const svOpenArrayHandle s, int indx1);
SVDPI_FUNC void svGetLogicArrElemVecVal(svLogicVecVal *d,
                                        const svOpenArrayHandle s, int indx1,
                                        ...);
SVDPI_FUNC void svGetLogicArrElem1VecVal(svLogicVecVal *d,
                                         const svOpenArrayHandle s,
                                         int indx1);
SVDPI_FUNC void svPutBitArrElemVecVal(const svOpenArrayHandle d,
                                      const svBitVecVal *s, int indx1, ...);
SVDPI_FUNC void svPutBitArrElem1VecVal(const svOpenArrayHandle d,
                                       const svBitVecVal *s, int indx1);
SVDPI_FUNC void svPutLogicArrElemVecVal(const svOpenArrayHandle d,
                                        const svLogicVecVal *s, int indx1,
                                        ...);
SVDPI_FUNC void svPutLogicArrElem1VecVal(const svOpenArrayHandle d,
                                         const svLogicVecVal *s, int indx1);

/* The scope of an imported function is the instance or package which has the
   import declaration.  These should only be used in functions which are
   declared with the context keyword. */

SVDPI_FUNC svScope svGetScope(void);
SVDPI_FUNC svScope svSetScope(const svScope scope);
SVDPI_FUNC const char *svGetNameFromScope(const svScope scope);
SVDPI_FUNC svScope svGetScopeFromName(const char *scopeName);
SVDPI_FUNC int svPutUserData(const svScope scope, void *userKey,
                             void *userData);
SVDPI_FUNC void *svGetUserData(const svScope scope, void *userKey);
SVDPI_FUNC int svGetCallerInfo(const char **fileName, int *lineNumber);

/* Imported tasks are never disabled during a call */

SVDPI_FUNC int svIsDisabledState(void);
SVDPI_FUNC void svAckDisabledState(void);

#ifdef __cplusplus
}
#endif

#endif /* INCLUDED_SVDPI */
