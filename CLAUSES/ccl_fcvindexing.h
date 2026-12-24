/*-----------------------------------------------------------------------

File  : ccl_fcvindexing.h

Author: Stephan Schulz

Contents

  Functions for handling frequency count vector indexing for clause
  subsumption.

  Copyright 2003 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

Changes

<1> Tue Jul  1 13:05:36 CEST 2003
    New
<2> Sun Feb  6 02:16:41 CET 2005 (actually 2 weeks or so earlier)
    Switched to IntMap

-----------------------------------------------------------------------*/

#ifndef CCL_FCVINDEXING

#define CCL_FCVINDEXING

#if USE_INTMAPOLD
   #include <clb_intmap_old.h>
#else
   #include <clb_intmap.h>
#endif

#include <ccl_freqvectors.h>

/*---------------------------------------------------------------------*/
/*                    Data type declarations                           */
/*---------------------------------------------------------------------*/


PERF_CTR_DECL(FVIndexTimer);


/* Upper bound for max_symbols and symbol_slack. Feature vectors have
   at most 4X+6 entries for X symbols (all features), so with this
   bound neither original symbols + slack nor the vector size in bytes
   can overflow. Larger vectors than memory allows still fail with
   "Out of Memory". */
#define FVI_MAX_SYMBOLS ((LONG_MAX/(long)sizeof(long) - 64)/8)

typedef struct fvindex_parms_cell
{
   FVCollectCell cspec;
   bool use_perm_vectors;
   bool eliminate_uninformative;
   long max_symbols;
   long symbol_slack;
}FVIndexParmsCell, *FVIndexParms_p;



/* A node of the index. The path from the root to a leaf (final
   node) spells out a feature vector. The leaf owns one copy of this
   vector, and all clauses stored at the leaf reference it (as their
   feature_vec) while they are in the index. */

typedef struct fv_index_cell
{
   bool         final;
   long         clause_count;
   FreqVector_p vec;           /* Only for final nodes, else NULL */
   union
   {
      IntMap_p successors;
      OrdSet_p  clauses;
   }u1;
}FVIndexCell, *FVIndex_p;

typedef struct fvi_anchor_cell
{
   FVCollect_p  cspec;
   PermVector_p perm_vector;
   FVIndex_p    index;
   long         storage;
}FVIAnchorCell, *FVIAnchor_p;


/*---------------------------------------------------------------------*/
/*                Exported Functions and Variables                     */
/*---------------------------------------------------------------------*/

/* extern FVIndexParmsCell FVIDefaultParameters; */

#define FVIndexParmsCellAlloc() (FVIndexParmsCell*)SizeMalloc(sizeof(FVIndexParmsCell))
#define FVIndexParmsCellFree(junk) SizeFree(junk, sizeof(FVIndexParmsCell))

void           FVIndexParmsInit(FVIndexParms_p parms);
FVIndexParms_p FVIndexParmsAlloc(void);
#define FVIndexParmsFree(junk) FVIndexParmsCellFree(junk)

#define FVIndexCellAlloc()    (FVIndexCell*)SizeMalloc(sizeof(FVIndexCell))
#define FVIndexCellFree(junk) SizeFree(junk, sizeof(FVIndexCell))

FVIndex_p FVIndexAlloc(void);
void      FVIndexFree(FVIndex_p junk);

#define FVIAnchorCellAlloc()    (FVIAnchorCell*)SizeMalloc(sizeof(FVIAnchorCell))
#define FVIAnchorCellFree(junk) SizeFree(junk, sizeof(FVIAnchorCell))

FVIAnchor_p FVIAnchorAlloc(FVCollect_p cspec, PermVector_p perm);
void        FVIAnchorFree(FVIAnchor_p junk);

#ifdef CONSTANT_MEM_ESTIMATE
#define FVINDEX_MEM 16
#else
#define FVINDEX_MEM MEMSIZE(FVIndexCell)
#endif

#define FVIndexStorage(index) ((index)?(index)->storage:0)

FVIndex_p   FVIndexGetNextNonEmptyNode(FVIndex_p node, long key);
void        FVIndexInsert(FVIAnchor_p index, Clause_p clause);

bool        FVIndexDelete(FVIAnchor_p index, Clause_p clause);

long        FVIndexCountNodes(FVIndex_p index, bool leaves, bool empty);

FreqVector_p FVIndexComputeVector(FVIAnchor_p anchor, Clause_p clause);
void         ClauseComputeFeatureVector(Clause_p clause, FVIAnchor_p anchor);
void         ClauseDropFeatureVector(Clause_p clause);
FreqVector_p ClauseGetFeatureVector(Clause_p clause, FVIAnchor_p anchor,
                                    bool *is_temp);
#ifndef NDEBUG
bool         ClauseFeatureVectorIsValid(Clause_p clause,
                                        FVIAnchor_p anchor);
#endif

void        FVIndexPrint(FILE* out, FVIndex_p index, bool fullterms);
#endif

/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
