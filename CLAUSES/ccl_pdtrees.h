/*-----------------------------------------------------------------------

  File  : ccl_pdtrees.h

  Author: Stephan Schulz

  Contents

  Perfect discrimination trees for optimized rewriting and
  subsumption. PDTrees are machines and have a state - each new search
  must initialize a tree to a consistent state, and only one search
  may be conducted at any given time.

  Copyright 1998, 1999 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Changes

  Created: Mon Jun 22 17:04:32 MET DST 1998

  -----------------------------------------------------------------------*/

#ifndef CCL_PDTREES

#define CCL_PDTREES

#if USE_INTMAPOLD
   #include <clb_intmap_old.h>
#else
   #include <clb_intmap.h>
#endif

#include <ccl_clausepos.h>
#include <clb_simple_stuff.h>
#include <clb_objmaps.h>

/*---------------------------------------------------------------------*/
/*                    Data type declarations                           */
/*---------------------------------------------------------------------*/

/* Which children of a node are tried during a search: those for
   function symbols (and de Bruijn variables, lambdas) and those for
   variables. A search tries them in the order given by its
   PDTIterCell, then the node is DONE. */
typedef enum {
   TRAVERSING_SYMBOLS = 0,
   TRAVERSING_VARIABLES = 1,
   DONE = 2
} TraversalState;


/* Each node caches two constraints for the subtree below it: the
   minimal weight of an indexed term and the maximal (youngest) date
   of an indexed clause. They are maintained lazily: insertions update
   clean values, deleting an entry that may have determined a value
   marks it dirty (PDT_CONSTR_DIRTY, outside the range of weights and
   dates), and dirty values are recomputed when a search needs them. */

#define PDT_CONSTR_DIRTY          (-1)
#define PDT_CONSTR_IS_DIRTY(val)  ((val) == PDT_CONSTR_DIRTY)

typedef enum
{
   PDT_SIZE_CONSTR,
   PDT_AGE_CONSTR
}PDTConstrKind;

/* A node in the perfect discrimination tree... */
typedef struct pdt_node_cell
{
   IntMap_p           f_alternatives;   /* Function symbols */
   PObjMap_p          v_alternatives;   /* Variables */
   PObjMap_p          db_alternatives;  /* DeBruijn alternatives */
   long               size_constr;      /* Only terms that have at
                                           least this weight are
                                           indexed at or beyond this
                                           node */
   SysDate            age_constr;       /* Only clauses that are older
                                           than this date are indexed
                                           at or beyond this node */
   struct pdt_node_cell *parent;        /* Back-pointer to next node
                                           towards the root */
   long               ref_count;        /* How many entries share this
                                           node? */
   OrdSet_p            entries;          /* Clauses that are indexed
                                           - this should be NULL at
                                           all but leaf nodes. */
   Term_p             variable;         /* If this  node corresponds
                                           to a variable, point to it
                                           (so that we can bind it
                                           while searching for
                                           matches) */
   bool               leaf;    /* In HO inner nodes can store clauses,
                                  so we mark leaves explicitly -- an optimization */
}PDTNodeCell, *PDTNode_p;

/* A PDTreeCell is an object encapsulating a PDTree. Searches use a
   separate iterator (PDTIterCell, below); the tree keeps one for
   reuse. */

struct pdt_iter_cell;

typedef struct pd_tree_cell
{
   PDTNode_p tree;
   PStack_p  term_stack;     /* For flattening the term in insertion,
                                deletion and PDTreeMatchPrefix() */
   struct pdt_iter_cell *iter_cache; /* Reused by PDTreeSearchStart(),
                                        NULL if none yet */
   long      node_count;     /* How many tree nodes? */
   long      clause_count;   /* How many clauses? */
   long      arr_storage_est;/* How much memory used by arrays? */
   unsigned  long match_count;   /* How often has the index been
                                    searched? */
   unsigned  long visited_count; /* How many nodes in the index have
                                    been visited? */
   TB_p      bank;            /* When we make a prefix term, we want to
                                 make it shared */
   Deleter   deleter;         /* frees the extra data stored in ClausePos_p */
}PDTreeCell, *PDTree_p;


/* One frame per node on the path from the root to the current node
   of a search. */

typedef struct pdt_frame_cell
{
   PDTNode_p      node;
   TraversalState state;      /* Index into the iterator's order[]:
                                 which children are being tried */
   PStack_p       var_iter;   /* Traversal of node->v_alternatives
                                 (allocated once per frame slot and
                                 reused) */
   PStackPointer  prev_subst; /* Substitution size before node was
                                 entered, for backtracking */
   Term_p         term;       /* Query subterm consumed to reach node
                                 (NULL for the root) */
}PDTFrameCell, *PDTFrame_p;

/* The state of a search for generalizations of a query term: the
   linearized rest of the query and the path in the tree. */

typedef struct pdt_iter_cell
{
   PDTree_p       tree;
   Term_p         term;        /* Query term */
   PStack_p       term_stack;  /* Rest of the query, in LR order */
   PDTFrame_p     frames;      /* Path from the root, frames[depth-1]
                                  is the current node */
   long           depth;       /* 0: search finished */
   long           size;        /* Allocated frame slots */
   OrdSetIter_p   entries;     /* Traversal of the entries of the
                                  current leaf, NULL if none */
   SysDate        term_date;   /* Normal form date of the query */
   long           term_weight; /* Weight of the rest of the query
                                  instance (for size constraints) */
   TraversalState order[2];    /* Order of symbol/variable children */
   bool           in_use;      /* For the tree's cached iterator */
}PDTIterCell, *PDTIter_p;

#define PDT_ITER_INIT_FRAMES 16

#define PDTIterCellAlloc()    (PDTIterCell*)SizeMalloc(sizeof(PDTIterCell))
#define PDTIterCellFree(junk) SizeFree(junk, sizeof(PDTIterCell))

/*---------------------------------------------------------------------*/
/*                Exported Functions and Variables                     */
/*---------------------------------------------------------------------*/

#ifdef PDT_COUNT_NODES
#define PDT_COUNT_INC(x) ((x)++)
extern unsigned long PDTNodeCounter;
#else
#define PDT_COUNT_INC(x)
#endif


#define PDNODE_FUN_INIT_ALT 8
#define PDNODE_FUN_GROW_ALT 6
#define PDNODE_VAR_INIT_ALT 4
#define PDNODE_VAR_GROW_ALT 4

#define  PDTREE_IGNORE_TERM_WEIGHT LONG_MAX
#define  PDTREE_IGNORE_NF_DATE     SysDateCreationTime()

#define   PDTreeCellAlloc()    (PDTreeCell*)SizeMalloc(sizeof(PDTreeCell))
#define   PDTreeCellFree(junk) SizeFree(junk, sizeof(PDTreeCell))


#ifdef CONSTANT_MEM_ESTIMATE
#define PDTREE_CELL_MEM 16
#else
#define PDTREE_CELL_MEM MEMSIZE(PDTreeCell)
#endif

PDTree_p  PDTreeAllocWDeleter(TB_p bank, Deleter deleter);
#define   PDTreeAlloc(bank) (PDTreeAllocWDeleter(bank, NULL))
void      PDTreeFree(PDTree_p tree);

#ifdef CONSTANT_MEM_ESTIMATE
#define PDTNODE_MEM 52
#else
#define PDTNODE_MEM MEMSIZE(PDTNodeCell)
#endif

#define   PDTreeStorage(tree)                   \
   ((tree)                                      \
    ?                                           \
    ((tree)->node_count*PDTNODE_MEM             \
     +(tree)->arr_storage_est                                           \
     +(tree)->clause_count*(PDTREE_CELL_MEM+CLAUSEPOSCELL_MEM))         \
    :                                                                   \
    0)

extern bool PDTreeUseAgeConstraints;
extern bool PDTreeUseSizeConstraints;

bool      PDTreeVerifyConstraints(PDTree_p tree);

#define   PDTNodeCellAlloc()    (PDTNodeCell*)SizeMalloc(sizeof(PDTNodeCell))
#define   PDTNodeCellFree(junk) SizeFree(junk, sizeof(PDTNodeCell))
PDTNode_p PDTNodeAlloc(void);
void      PDTNodeFree(PDTNode_p tree, Deleter deleter);

void      TermLRTraverseInit(PStack_p stack, Term_p term);
Term_p    TermLRTraverseNext(PStack_p stack);
Term_p    TermLRTraversePrev(PStack_p stack, Term_p term);

bool      PDTreeInsert(PDTree_p tree, ClausePos_p demod_side);
bool      PDTreeInsertTerm(PDTree_p tree, Term_p term,
                           ClausePos_p demod_side, bool store_data);
long      PDTreeDelete(PDTree_p tree, Term_p term, Clause_p clause);
PDTNode_p PDTreeMatchPrefix(PDTree_p tree, Term_p term,
                            long* matched, long* remains);

PDTIter_p   PDTreeSearchStart(PDTree_p tree, Term_p term,
                              SysDate age_constr, bool prefer_general);
void        PDTreeSearchEnd(PDTIter_p iter);
PDTNode_p   PDTIterNextLeaf(PDTIter_p iter, Subst_p subst);
ClausePos_p PDTIterNextDemodulator(PDTIter_p iter, Subst_p subst);

void PDTreePrint(FILE* out, PDTree_p tree);

#endif

/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
