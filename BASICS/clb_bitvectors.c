/*-----------------------------------------------------------------------

  File  : clb_bitvectors.c

  Author: Stephan Schulz

  Contents

  Sets of non-negative integers as bit vectors of variable length.
  See clb_bitvectors.h.

  Copyright 2026 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Changes

  Created: Sun Nov 29 2026

  -----------------------------------------------------------------------*/

#include "clb_bitvectors.h"



/*---------------------------------------------------------------------*/
/*                        Global Variables                             */
/*---------------------------------------------------------------------*/


/*---------------------------------------------------------------------*/
/*                      Forward Declarations                           */
/*---------------------------------------------------------------------*/


/*---------------------------------------------------------------------*/
/*                         Internal Functions                          */
/*---------------------------------------------------------------------*/

/*-----------------------------------------------------------------------
//
// Function: bitvec_alloc()
//
//   Allocate a vector with room for alloc words. Its len is 0 and its
//   words are uninitialized, so it is not yet a valid vector.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static BitVec_p bitvec_alloc(long alloc)
{
   BitVec_p handle;

   assert(alloc > 0);
   handle = SizeMalloc(sizeof(BitVecCell)+alloc*sizeof(BitVecWord));
   handle->alloc = alloc;
   handle->len   = 0;
   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: bitvec_normalize()
//
//   Drop trailing zero words. If no word is left, free the vector and
//   return NULL (the empty set), otherwise return the vector.
//
// Global Variables: -
//
// Side Effects    : May free the vector
//
/----------------------------------------------------------------------*/

static BitVec_p bitvec_normalize(BitVec_p vec)
{
   while(vec->len && !vec->bits[vec->len-1])
   {
      vec->len--;
   }
   if(!vec->len)
   {
      BitVecFree(vec);
      return NULL;
   }
   return vec;
}


/*-----------------------------------------------------------------------
//
// Function: bitvec_extend()
//
//   Make sure that *vec (which must not be empty) uses at least len
//   words. New words are 0. The vector may be reallocated. Since
//   the new top words are 0, the result is not normalized if len is
//   larger than the old length - the caller has to set a bit there.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static void bitvec_extend(BitVec_p *vec, long len)
{
   BitVec_p handle = *vec, new;
   long     alloc;

   assert(handle);
   if(len > handle->alloc)
   {
      alloc = MAX(len, 2*handle->alloc);
      new = bitvec_alloc(alloc);
      memcpy(new->bits, handle->bits, handle->len*sizeof(BitVecWord));
      new->len = handle->len;
      BitVecFree(handle);
      handle = new;
      *vec = handle;
   }
   if(len > handle->len)
   {
      memset(handle->bits+handle->len, 0,
             (len-handle->len)*sizeof(BitVecWord));
      handle->len = len;
   }
}


/*---------------------------------------------------------------------*/
/*                         Exported Functions                          */
/*---------------------------------------------------------------------*/

/*-----------------------------------------------------------------------
//
// Function: BitVecFree()
//
//   Free a bit vector. NULL (the empty set) is accepted.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void BitVecFree(BitVec_p junk)
{
   if(junk)
   {
      SizeFree(junk, sizeof(BitVecCell)+junk->alloc*sizeof(BitVecWord));
   }
}


/*-----------------------------------------------------------------------
//
// Function: BitVecCopy()
//
//   Return a copy of vec (with no spare words).
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

BitVec_p BitVecCopy(BitVec_p vec)
{
   BitVec_p handle;

   if(!vec)
   {
      return NULL;
   }
   handle = bitvec_alloc(vec->len);
   memcpy(handle->bits, vec->bits, vec->len*sizeof(BitVecWord));
   handle->len = vec->len;
   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecSingleton()
//
//   Return the set {i}.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

BitVec_p BitVecSingleton(long i)
{
   BitVec_p handle = NULL;

   BitVecInsert(&handle, i);
   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecInsert()
//
//   Insert i into *vec. Return true if it was new.
//
// Global Variables: -
//
// Side Effects    : Changes *vec, memory operations
//
/----------------------------------------------------------------------*/

bool BitVecInsert(BitVec_p *vec, long i)
{
   long w = BitVecWordIndex(i);

   assert(i >= 0);
   if(BitVecContains(*vec, i))
   {
      return false;
   }
   if(!*vec)
   {
      *vec = bitvec_alloc(w+1);
   }
   bitvec_extend(vec, w+1);
   (*vec)->bits[w] |= BitVecWordMask(i);
   return true;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecDelete()
//
//   Remove i from *vec. Return true if it was in *vec.
//
// Global Variables: -
//
// Side Effects    : Changes *vec, may free it
//
/----------------------------------------------------------------------*/

bool BitVecDelete(BitVec_p *vec, long i)
{
   if(!BitVecContains(*vec, i))
   {
      return false;
   }
   (*vec)->bits[BitVecWordIndex(i)] &= ~BitVecWordMask(i);
   *vec = bitvec_normalize(*vec);
   return true;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecUnion()
//
//   Return a new vector with the union of vec1 and vec2.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

BitVec_p BitVecUnion(BitVec_p vec1, BitVec_p vec2)
{
   BitVec_p res = BitVecCopy(vec1);

   BitVecUnionInto(&res, vec2);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecIntersection()
//
//   Return a new vector with the intersection of vec1 and vec2.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

BitVec_p BitVecIntersection(BitVec_p vec1, BitVec_p vec2)
{
   BitVec_p res;
   long     i, len;

   if(!vec1 || !vec2)
   {
      return NULL;
   }
   len = MIN(vec1->len, vec2->len);
   res = bitvec_alloc(len);
   for(i=0; i<len; i++)
   {
      res->bits[i] = vec1->bits[i] & vec2->bits[i];
   }
   res->len = len;
   return bitvec_normalize(res);
}


/*-----------------------------------------------------------------------
//
// Function: BitVecDifference()
//
//   Return a new vector with the elements of vec1 that are not in
//   vec2.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

BitVec_p BitVecDifference(BitVec_p vec1, BitVec_p vec2)
{
   BitVec_p res = BitVecCopy(vec1);

   BitVecDifferenceInto(&res, vec2);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecWithout()
//
//   Return a new vector with the elements of vec except i.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

BitVec_p BitVecWithout(BitVec_p vec, long i)
{
   BitVec_p res = BitVecCopy(vec);

   BitVecDelete(&res, i);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecUnionInto()
//
//   Add the elements of vec2 to *vec1.
//
// Global Variables: -
//
// Side Effects    : Changes *vec1, memory operations
//
/----------------------------------------------------------------------*/

void BitVecUnionInto(BitVec_p *vec1, BitVec_p vec2)
{
   long i;

   if(!vec2)
   {
      return;
   }
   if(!*vec1)
   {
      *vec1 = BitVecCopy(vec2);
      return;
   }
   bitvec_extend(vec1, vec2->len);
   for(i=0; i<vec2->len; i++)
   {
      (*vec1)->bits[i] |= vec2->bits[i];
   }
}


/*-----------------------------------------------------------------------
//
// Function: BitVecIntersectionInto()
//
//   Remove the elements of *vec1 that are not in vec2.
//
// Global Variables: -
//
// Side Effects    : Changes *vec1, may free it
//
/----------------------------------------------------------------------*/

void BitVecIntersectionInto(BitVec_p *vec1, BitVec_p vec2)
{
   BitVec_p handle = *vec1;
   long     i;

   if(!handle)
   {
      return;
   }
   if(!vec2)
   {
      BitVecFree(handle);
      *vec1 = NULL;
      return;
   }
   handle->len = MIN(handle->len, vec2->len);
   for(i=0; i<handle->len; i++)
   {
      handle->bits[i] &= vec2->bits[i];
   }
   *vec1 = bitvec_normalize(handle);
}


/*-----------------------------------------------------------------------
//
// Function: BitVecDifferenceInto()
//
//   Remove the elements of vec2 from *vec1.
//
// Global Variables: -
//
// Side Effects    : Changes *vec1, may free it
//
/----------------------------------------------------------------------*/

void BitVecDifferenceInto(BitVec_p *vec1, BitVec_p vec2)
{
   BitVec_p handle = *vec1;
   long     i, len;

   if(!handle || !vec2)
   {
      return;
   }
   len = MIN(handle->len, vec2->len);
   for(i=0; i<len; i++)
   {
      handle->bits[i] &= ~vec2->bits[i];
   }
   *vec1 = bitvec_normalize(handle);
}


/*-----------------------------------------------------------------------
//
// Function: BitVecEqual()
//
//   Return true if vec1 and vec2 have the same elements.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool BitVecEqual(BitVec_p vec1, BitVec_p vec2)
{
   if(!vec1 || !vec2)
   {
      return vec1 == vec2;
   }
   return (vec1->len == vec2->len) &&
      (memcmp(vec1->bits, vec2->bits, vec1->len*sizeof(BitVecWord))==0);
}


/*-----------------------------------------------------------------------
//
// Function: BitVecIsSubset()
//
//   Return true if every element of vec1 is in vec2.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool BitVecIsSubset(BitVec_p vec1, BitVec_p vec2)
{
   long i;

   if(!vec1)
   {
      return true;
   }
   if(!vec2 || vec1->len > vec2->len)
   {
      return false; /* Top word of vec1 is not 0 */
   }
   for(i=0; i<vec1->len; i++)
   {
      if(vec1->bits[i] & ~vec2->bits[i])
      {
         return false;
      }
   }
   return true;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecIntersects()
//
//   Return true if vec1 and vec2 have a common element.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool BitVecIntersects(BitVec_p vec1, BitVec_p vec2)
{
   long i, len;

   if(!vec1 || !vec2)
   {
      return false;
   }
   len = MIN(vec1->len, vec2->len);
   for(i=0; i<len; i++)
   {
      if(vec1->bits[i] & vec2->bits[i])
      {
         return true;
      }
   }
   return false;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecCardinality()
//
//   Return the number of elements of vec.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

long BitVecCardinality(BitVec_p vec)
{
   long i, res = 0;

   if(vec)
   {
      for(i=0; i<vec->len; i++)
      {
         res += __builtin_popcountll(vec->bits[i]);
      }
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: BitVecNext()
//
//   Return the smallest element of vec that is >= i, or -1 if there
//   is none. Iterate over a set with
//   for(i=BitVecNext(vec,0); i!=-1; i=BitVecNext(vec,i+1)).
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

long BitVecNext(BitVec_p vec, long i)
{
   long       w;
   BitVecWord word;

   assert(i >= 0);
   if(!vec)
   {
      return -1;
   }
   w = BitVecWordIndex(i);
   if(w >= vec->len)
   {
      return -1;
   }
   /* Mask off the bits below i in the first word */
   word = vec->bits[w] & ~(BitVecWordMask(i)-1);
   while(!word)
   {
      w++;
      if(w == vec->len)
      {
         return -1;
      }
      word = vec->bits[w];
   }
   return w*BITVEC_WORD_BITS + __builtin_ctzll(word);
}


/*-----------------------------------------------------------------------
//
// Function: BitVecPrint()
//
//   Print vec as a set of integers, e.g. {1,5,64}.
//
// Global Variables: -
//
// Side Effects    : Output
//
/----------------------------------------------------------------------*/

void BitVecPrint(FILE* out, BitVec_p vec)
{
   long i;
   char *sep = "";

   fputc('{', out);
   for(i=BitVecNext(vec, 0); i!=-1; i=BitVecNext(vec, i+1))
   {
      fprintf(out, "%s%ld", sep, i);
      sep = ",";
   }
   fputc('}', out);
}


/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
