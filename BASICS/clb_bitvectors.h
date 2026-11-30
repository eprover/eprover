/*-----------------------------------------------------------------------

  File  : clb_bitvectors.h

  Author: Stephan Schulz

  Contents

  Sets of non-negative integers represented as bit vectors of
  variable length. The empty set is represented by NULL (as for
  PTrees and OrdSets). A non-empty vector is a single memory block
  with a header and the words of the vector. It is kept in canonical
  form: the last used word is never 0. Hence equality is a simple
  comparison of the used words, and the empty set never occupies
  memory.

  There are two kinds of operations: Functional operations
  (BitVecUnion(), BitVecDifference(), ...) return a newly allocated
  result and leave the arguments unchanged. Destructive operations
  (BitVecInsert(), BitVecUnionInto(), ...) take a reference to a
  vector and change it in place. They may reallocate or free the
  vector (if it becomes empty).

  Copyright 2026 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Changes

  Created: Sun Nov 29 2026

  -----------------------------------------------------------------------*/

#ifndef CLB_BITVECTORS

#define CLB_BITVECTORS

#include <stdint.h>
#include <string.h>
#include <clb_memory.h>


/*---------------------------------------------------------------------*/
/*                    Data type declarations                           */
/*---------------------------------------------------------------------*/

typedef uint64_t BitVecWord;

#define BITVEC_WORD_BITS 64

typedef struct bitveccell
{
   long       alloc;    /* Number of words allocated */
   long       len;      /* Number of words used, bits[len-1] != 0 */
   BitVecWord bits[];   /* Bit i is bit i%64 of word i/64 */
}BitVecCell, *BitVec_p;


/*---------------------------------------------------------------------*/
/*                Exported Functions and Variables                     */
/*---------------------------------------------------------------------*/

#define BitVecWordIndex(i) ((i)/BITVEC_WORD_BITS)
#define BitVecWordMask(i)  (((BitVecWord)1)<<((i)%BITVEC_WORD_BITS))

#define BitVecIsEmpty(vec) ((vec)==NULL)

void     BitVecFree(BitVec_p junk);
BitVec_p BitVecCopy(BitVec_p vec);
BitVec_p BitVecSingleton(long i);

static inline bool BitVecContains(BitVec_p vec, long i);
bool     BitVecInsert(BitVec_p *vec, long i);
bool     BitVecDelete(BitVec_p *vec, long i);

BitVec_p BitVecUnion(BitVec_p vec1, BitVec_p vec2);
BitVec_p BitVecIntersection(BitVec_p vec1, BitVec_p vec2);
BitVec_p BitVecDifference(BitVec_p vec1, BitVec_p vec2);
BitVec_p BitVecWithout(BitVec_p vec, long i);

void     BitVecUnionInto(BitVec_p *vec1, BitVec_p vec2);
void     BitVecIntersectionInto(BitVec_p *vec1, BitVec_p vec2);
void     BitVecDifferenceInto(BitVec_p *vec1, BitVec_p vec2);

bool     BitVecEqual(BitVec_p vec1, BitVec_p vec2);
bool     BitVecIsSubset(BitVec_p vec1, BitVec_p vec2);
bool     BitVecIntersects(BitVec_p vec1, BitVec_p vec2);

long     BitVecCardinality(BitVec_p vec);
long     BitVecNext(BitVec_p vec, long i);

#define  BitVecStorage(vec) \
   ((vec)?(long)(sizeof(BitVecCell)+(vec)->alloc*sizeof(BitVecWord)):0)

void     BitVecPrint(FILE* out, BitVec_p vec);


/*---------------------------------------------------------------------*/
/*                     Inline functions                                */
/*---------------------------------------------------------------------*/


/*-----------------------------------------------------------------------
//
// Function: BitVecContains()
//
//   Return true if i is in vec.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static inline bool BitVecContains(BitVec_p vec, long i)
{
   long w = BitVecWordIndex(i);

   assert(i >= 0);
   return vec && (w < vec->len) && (vec->bits[w] & BitVecWordMask(i));
}

#endif

/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
