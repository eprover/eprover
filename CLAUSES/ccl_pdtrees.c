/*-----------------------------------------------------------------------

  File  : ccl_pdtrees.c

  Author: Stephan Schulz

  Contents

  Perfect discrimination trees for optimized rewriting.

  Copyright 1998, 1999 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Changes

  Created: Jun 24 00:55:29 MET DST 1998

  -----------------------------------------------------------------------*/

#include "ccl_pdtrees.h"
#include <clb_ptrees.h>
#include <cte_lambda.h>
#include "ccl_derivation.h"


/*---------------------------------------------------------------------*/
/*                        Global Variables                             */
/*---------------------------------------------------------------------*/

bool PDTreeUseAgeConstraints  = true;
bool PDTreeUseSizeConstraints = true;

#ifdef PDT_COUNT_NODES
unsigned long PDTNodeCounter = 0;
#endif

/*---------------------------------------------------------------------*/
/*                      Forward Declarations                           */
/*---------------------------------------------------------------------*/

static long pdt_node_get_constr(PDTNode_p node, PDTConstrKind kind);
static long pdt_node_verify_constr(PDTNode_p node, PDTConstrKind kind,
                                   bool *ok);

/*---------------------------------------------------------------------*/
/*                         Internal Functions                          */
/*---------------------------------------------------------------------*/

void print_t_stack(Sig_p sig, PStack_p stack)
{
   if(PStackEmpty(stack))
   {
      fprintf(stderr, " - ");
   }
   for(long i=PStackGetTopSP(stack); i>=0; i--)
   {
      TermPrintDbg(stderr, PStackElementP(stack, i), sig, DEREF_NEVER);
      fprintf(stderr, ", ");
   }
}

/*-----------------------------------------------------------------------
//
// Function: pdt_alt_key_cmp()
//
//   Compare two keys of the variable and de Bruijn alternatives of a
//   node (free variables, applied free variables and de Bruijn
//   variables) structurally: by kind, f_code, type and, recursively,
//   arguments. Unlike the term addresses, this does not depend on the
//   memory layout, so the order in which the alternatives are tried
//   (and hence the search) is reproducible. It also does not require
//   the terms to be shared, or shared in the same bank (as for lookups
//   with normalized copies).
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static int pdt_alt_key_cmp(const void* key1, const void* key2)
{
   const Term_p t1 = (const Term_p)key1;
   const Term_p t2 = (const Term_p)key2;
   int res;

   if(t1 == t2)
   {
      return 0;
   }
   /* de Bruijn indices may coincide with function symbol codes */
   res = (!!TermIsDBVar(t1)) - (!!TermIsDBVar(t2));
   if(res)
   {
      return res;
   }
   res = (t1->f_code > t2->f_code) - (t1->f_code < t2->f_code);
   if(res)
   {
      return res;
   }
   res = (t1->arity > t2->arity) - (t1->arity < t2->arity);
   if(res)
   {
      return res;
   }
   res = (t1->type->type_uid > t2->type->type_uid) -
      (t1->type->type_uid < t2->type->type_uid);
   for(int i=0; !res && i<t1->arity; i++)
   {
      res = pdt_alt_key_cmp(t1->args[i], t2->args[i]);
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: pdtree_default_cell_free()
//
//   Free a node cell (but not potential children et al.)
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static void pdtree_default_cell_free(PDTNode_p junk)
{
   assert(junk);
   assert(junk->f_alternatives);
   assert(!junk->entries);

   IntMapFree(junk->f_alternatives);
   PDTNodeCellFree(junk);
}


/*-----------------------------------------------------------------------
//
// Function: pdt_select_alt_ref()
//
//   Return a pointer to the position where the alternative to term is
//   stored.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static void* pdt_select_alt_ref(PDTree_p tree, PDTNode_p node, Term_p term)
{
   void* res;
   bool added_objmap_node = false;

   if(TermIsTopLevelFreeVar(term))
   {
      res = (PObjMapGetRef(&node->v_alternatives, term, pdt_alt_key_cmp, &added_objmap_node));
      assert(node->v_alternatives);
   }
   else if(TermIsDBVar(term) || TermIsAppliedDBVar(term) || TermIsLambda(term))
   {
      term = TermIsDBVar(term) ? term : term->args[0];
      res = (PObjMapGetRef(&node->db_alternatives, term, pdt_alt_key_cmp, &added_objmap_node));
      assert(node->db_alternatives);
   }
   else
   {
      tree->arr_storage_est -= IntMapStorage(node->f_alternatives);
      res = IntMapGetRef(node->f_alternatives, term->f_code);
      tree->arr_storage_est += IntMapStorage(node->f_alternatives);
   }

   tree->arr_storage_est += added_objmap_node ? SizeOfPObjNode() : 0;

   return res;
}

/*-----------------------------------------------------------------------
//
// Function: pdt_select_next()
//
//   Find an alternative node based on the term given. The difference
//   between this function and pdt_select_alt_ref is that no node in
//   the underlying data structures will be created.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static void* pdt_select_next(PDTree_p tree, PDTNode_p node, Term_p term)
{
   void* res;

   if(TermIsTopLevelFreeVar(term))
   {
      res = PObjMapFind(&node->v_alternatives, term, pdt_alt_key_cmp);
   }
   else if(TermIsDBVar(term) || TermIsAppliedDBVar(term) || TermIsLambda(term))
   {
      term = TermIsDBVar(term) ? term : term->args[0];
      res = PObjMapFind(&node->db_alternatives, term, pdt_alt_key_cmp);
   }
   else
   {
      tree->arr_storage_est -= IntMapStorage(node->f_alternatives);
      res = IntMapGetVal(node->f_alternatives, term->f_code);
      tree->arr_storage_est += IntMapStorage(node->f_alternatives);
   }

   return res;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_index_term()
//
//   Return the form of term that is indexed and searched for: eta
//   expanded for non-FO patterns, eta reduced otherwise (no change
//   for first-order terms).
//
// Global Variables: -
//
// Side Effects    : May create terms
//
/----------------------------------------------------------------------*/

static Term_p pdt_index_term(Term_p term)
{
   if(TermIsNonFOPattern(term))
   {
      return LambdaEtaExpandDB(term);
   }
   return LambdaEtaReduceDB(term);
}


/*-----------------------------------------------------------------------
//
// Function: pdt_constr_neutral()
//
//   Return the constraint value of a node without entries: no term
//   is small enough, no clause is young enough.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static inline long pdt_constr_neutral(PDTConstrKind kind)
{
   return (kind == PDT_SIZE_CONSTR)? LONG_MAX : SysDateCreationTime();
}


/*-----------------------------------------------------------------------
//
// Function: pdt_constr_combine()
//
//   Combine two constraint values: the minimal term weight or the
//   maximal (youngest) clause date.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static inline long pdt_constr_combine(PDTConstrKind kind, long v1, long v2)
{
   return (kind == PDT_SIZE_CONSTR)? MIN(v1, v2) : SysDateMaximum(v1, v2);
}


/*-----------------------------------------------------------------------
//
// Function: pdt_entry_constr()
//
//   Return the constraint value of a single entry: the weight of the
//   indexed term or the date of its clause (entries without a clause
//   count as created at the very beginning).
//
// Global Variables: -
//
// Side Effects    : May create terms (via pdt_index_term())
//
/----------------------------------------------------------------------*/

static long pdt_entry_constr(ClausePos_p entry, PDTConstrKind kind)
{
   if(kind == PDT_SIZE_CONSTR)
   {
      return TermStandardWeight(pdt_index_term(ClausePosGetSide(entry)));
   }
   return entry->clause? entry->clause->date : SysDateCreationTime();
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_constr_field()
//
//   Return a pointer to the cached constraint of kind in node.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static inline long* pdt_node_constr_field(PDTNode_p node, PDTConstrKind kind)
{
   return (kind == PDT_SIZE_CONSTR)? &(node->size_constr) : &(node->age_constr);
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_compute_constr()
//
//   Compute the constraint of kind for node from its entries and its
//   children. If verify, the children's values are recomputed as well
//   (and checked), otherwise their cached values are used (and
//   recomputed only if dirty). Return the value (it is not stored).
//
// Global Variables: -
//
// Side Effects    : Updates dirty constraints of children (if not
//                   verify)
//
/----------------------------------------------------------------------*/

static long pdt_node_compute_constr(PDTNode_p node, PDTConstrKind kind,
                                    bool verify, bool *ok)
{
   long         res = pdt_constr_neutral(kind);
   OrdSetIter_p entry_iter;
   OrdSet_p     cell;
   IntMapIter_p f_iter;
   FunCode      dummy;
   PDTNode_p    child;
   PStack_p     objmap_iter;

   entry_iter = OrdSetTraverseInit(node->entries);
   while((cell = OrdSetTraverseNext(entry_iter)))
   {
      res = pdt_constr_combine(kind, res, pdt_entry_constr(cell->key, kind));
   }
   OrdSetTraverseExit(entry_iter);
   if(node->leaf)
   {
      return res;
   }

#define PDT_COMBINE_CHILD(child)                                     \
   res = pdt_constr_combine(kind, res,                               \
                            verify?                                  \
                            pdt_node_verify_constr((child), kind, ok): \
                            pdt_node_get_constr((child), kind))

   f_iter = IntMapIterAlloc(node->f_alternatives, 0, LONG_MAX);
   while((child = IntMapIterNext(f_iter, &dummy)))
   {
      PDT_COMBINE_CHILD(child);
   }
   IntMapIterFree(f_iter);

   objmap_iter = PStackAlloc();
   PObjMapTraverseInit(node->v_alternatives, objmap_iter);
   while((child = PObjMapTraverseNext(objmap_iter, NULL)))
   {
      PDT_COMBINE_CHILD(child);
   }
   PObjMapTraverseInit(node->db_alternatives, objmap_iter);
   while((child = PObjMapTraverseNext(objmap_iter, NULL)))
   {
      PDT_COMBINE_CHILD(child);
   }
   PObjMapTraverseExit(objmap_iter);
   PStackFree(objmap_iter);
#undef PDT_COMBINE_CHILD

   return res;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_verify_constr()
//
//   Recompute the constraint of kind for the subtree at node from
//   scratch and return it. If the cached value of node or of any node
//   below it is clean but different, set *ok to false.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static long pdt_node_verify_constr(PDTNode_p node, PDTConstrKind kind,
                                   bool *ok)
{
   long actual = pdt_node_compute_constr(node, kind, true, ok);
   long cached = *pdt_node_constr_field(node, kind);

   if(!PDT_CONSTR_IS_DIRTY(cached) && cached != actual)
   {
      *ok = false;
   }
   return actual;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_get_constr()
//
//   Return the constraint of kind for node: the cached value, or, if
//   it is dirty, the recomputed (and then cached) one.
//
// Global Variables: -
//
// Side Effects    : May update the cache of node and its descendants
//
/----------------------------------------------------------------------*/

static long pdt_node_get_constr(PDTNode_p node, PDTConstrKind kind)
{
   long *field = pdt_node_constr_field(node, kind);

   if(PDT_CONSTR_IS_DIRTY(*field))
   {
      *field = pdt_node_compute_constr(node, kind, false, NULL);
   }
   return *field;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_constr_insert()
//
//   Update the constraints of node for a new entry below it with the
//   given term weight and clause date. Dirty values stay dirty.
//
// Global Variables: -
//
// Side Effects    : Changes node
//
/----------------------------------------------------------------------*/

static void pdt_node_constr_insert(PDTNode_p node, long weight, SysDate date)
{
   if(!PDT_CONSTR_IS_DIRTY(node->size_constr))
   {
      node->size_constr = MIN(weight, node->size_constr);
   }
   if(!PDT_CONSTR_IS_DIRTY(node->age_constr))
   {
      node->age_constr = SysDateMaximum(date, node->age_constr);
   }
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_constr_delete()
//
//   Update the constraints of node for a removed entry below it with
//   the given term weight and clause date: if the entry may have
//   determined a value, mark it dirty.
//
// Global Variables: -
//
// Side Effects    : Changes node
//
/----------------------------------------------------------------------*/

static void pdt_node_constr_delete(PDTNode_p node, long weight, SysDate date)
{
   if(node->size_constr == weight)
   {
      node->size_constr = PDT_CONSTR_DIRTY;
   }
   if(SysDateEqual(node->age_constr, date))
   {
      node->age_constr = PDT_CONSTR_DIRTY;
   }
}


/*-----------------------------------------------------------------------
//
// Function: delete_clause_entries()
//
//   Consider *root as a PTree of ClausePos_p and delete all entries
//   from it that describe a position in clause. Return number of
//   clauses.
//
// Global Variables: -
//
// Side Effects    : Changes tree
//
/----------------------------------------------------------------------*/

static long  delete_clause_entries(OrdSet_p *root, Clause_p clause, Deleter deleter)
{
   long        res = 0;
   OrdSetIter_p    trav_stack;
   PStack_p    store = PStackAlloc();
   OrdSet_p     handle;
   ClausePos_p pos;

   trav_stack = OrdSetTraverseInit(*root);
   while((handle = OrdSetTraverseNext(trav_stack)))
   {
      pos = handle->key;
      if(pos->clause == clause)
      {
         PStackPushP(store, pos);
      }
   }
   OrdSetTraverseExit(trav_stack);

   while(!PStackEmpty(store))
   {
      pos = PStackPopP(store);
      OrdSetDeleteEntry(root, pos);
      ClausePosCellFreeWDeleter(pos, deleter);
      res++;
   }
   PStackFree(store);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_top()
//
//   Return the frame of the current node of a search (which must not
//   be finished).
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static inline PDTFrame_p pdt_iter_top(PDTIter_p iter)
{
   assert(iter->depth > 0);
   return &(iter->frames[iter->depth-1]);
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_push()
//
//   Enter node, reached by consuming the query subterm term (NULL for
//   the root) with the substitution at size prev_subst: push a fresh
//   frame for it.
//
// Global Variables: -
//
// Side Effects    : Changes iter, memory operations
//
/----------------------------------------------------------------------*/

static void pdt_iter_push(PDTIter_p iter, PDTNode_p node, Term_p term,
                          PStackPointer prev_subst)
{
   PDTFrame_p frame;

   if(iter->depth == iter->size)
   {
      long       new_size = 2*iter->size;
      PDTFrame_p new_frames = SizeMalloc(new_size*sizeof(PDTFrameCell));

      memcpy(new_frames, iter->frames, iter->size*sizeof(PDTFrameCell));
      for(long i=iter->size; i<new_size; i++)
      {
         new_frames[i].var_iter = NULL;
      }
      SizeFree(iter->frames, iter->size*sizeof(PDTFrameCell));
      iter->frames = new_frames;
      iter->size   = new_size;
   }
   frame = &(iter->frames[iter->depth++]);
   frame->node       = node;
   frame->term       = term;
   frame->prev_subst = prev_subst;
   frame->state      = 0;
   if(!frame->var_iter)
   {
      frame->var_iter = PStackAlloc();
   }
   if(iter->order[0] == TRAVERSING_VARIABLES)
   {
      PObjMapTraverseInit(node->v_alternatives, frame->var_iter);
   }
   else
   {
      PStackReset(frame->var_iter);
   }
#ifdef MEASURE_EXPENSIVE
   if(term)
   {
      iter->tree->visited_count++;
   }
#endif
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_verify_node_constr()
//
//   Check if the current node is consistent with the query
//   constraints (size and age of the indexed terms).
//
// Global Variables: PDTreeUseSizeConstraints, PDTreeUseAgeConstraints
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static bool pdt_iter_verify_node_constr(PDTIter_p iter)
{
   PDTNode_p node = pdt_iter_top(iter)->node;

   PDT_COUNT_INC(PDTNodeCounter);

   /* Is largest term at or beyond node greater than the query term? */

   if(PDTreeUseSizeConstraints &&
      (iter->term_weight < pdt_node_get_constr(node, PDT_SIZE_CONSTR)))
   {
      return false;
   }

   /* Is the youngest clause stored at or beyond node younger than the
      query terms normal form date ? */

   if(PDTreeUseAgeConstraints &&
      iter->term_date != PDTREE_IGNORE_NF_DATE &&
      !SysDateIsEarlier(iter->term_date,
                        pdt_node_get_constr(node, PDT_AGE_CONSTR)))
   {
      return false;
   }
   return true;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_forward()
//
//   Find the next open alternative of the current node and advance to
//   it. If none exists, the current frame is set to DONE.
//
// Global Variables: -
//
// Side Effects    : Changes iter, subst
//
/----------------------------------------------------------------------*/

static void pdt_iter_forward(PDTIter_p iter, Subst_p subst)
{
   PDTFrame_p frame = pdt_iter_top(iter);
   PDTNode_p  handle = frame->node, next = NULL;
   Term_p     term = PStackGetSP(iter->term_stack) ?
      PStackTopP(iter->term_stack) : NULL;

   if(!term)
   {
      frame->state = DONE;
      PStackReset(frame->var_iter);
   }

   while(frame->state < DONE)
   {
      PStackPointer prev_binding = PStackGetSP(subst);

      if(iter->order[frame->state] == TRAVERSING_SYMBOLS)
      {
         frame->state++;
         if(iter->order[frame->state] == TRAVERSING_VARIABLES)
         {
            PObjMapTraverseInit(handle->v_alternatives, frame->var_iter);
         }
         if(!TermIsTopLevelFreeVar(term))
         {
            Term_p query =
               TermIsPhonyApp(term) ? (assert(TermIsDBVar(term->args[0])), term->args[0]):
                                      term;
            // using nested DB symbol for indentifying Lambda expression
            if(TermIsDBVar(query) || TermIsLambda(query))
            {
               next = PObjMapFind(&handle->db_alternatives,
                                  TermIsDBVar(query) ? query : query->args[0], pdt_alt_key_cmp);
            }
            else
            {
               next = IntMapGetVal(handle->f_alternatives,term->f_code);
            }
            if(next)
            {
               TermLRTraverseNext(iter->term_stack);
               pdt_iter_push(iter, next, term, prev_binding);
               break;
            }
         }
      }
      else
      {
         assert(iter->order[frame->state] == TRAVERSING_VARIABLES);
         next = PObjMapTraverseNext(frame->var_iter, NULL);
         if(next)
         {
            assert(next->variable);
            bool success=false;
            if(next->variable->type == term->type)
            {
               Term_p hd_var =
                  TermIsAppliedFreeVar(next->variable) ? next->variable->args[0]
                                                       : next->variable;
               if(hd_var->binding && problemType == PROBLEM_FO)
               {
                  success = (hd_var->binding == term);
               }
               else
               {
                  success = SubstMatchComplete(next->variable, term, subst);
               }

               if(success)
               {
                  PStackDiscardTop(iter->term_stack);
                  iter->term_weight -= (TermStandardWeight(term) -
                                        TermStandardWeight(next->variable));
                  pdt_iter_push(iter, next, term, prev_binding);
                  assert(hd_var->binding);
                  assert(problemType != PROBLEM_FO || next->variable->binding);
                  break;
               }
            }
         }
         else
         {
            frame->state++;
         }
      }
   }
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_backtrack()
//
//   Leave the current node: restore the query rest, the size bound
//   and the substitution as they were before it was entered.
//
// Global Variables: -
//
// Side Effects    : Changes iter, subst
//
/----------------------------------------------------------------------*/

static void pdt_iter_backtrack(PDTIter_p iter, Subst_p subst)
{
   PDTFrame_p frame  = pdt_iter_top(iter);
   PDTNode_p  handle = frame->node;

   if(handle->variable && TermIsTopLevelFreeVar(handle->variable))
   {
      assert(!TermIsFreeVar(handle->variable) || handle->variable->binding);
      assert(!TermIsAppliedFreeVar(handle->variable) ||
               handle->variable->args[0]->binding);
      iter->term_weight += (TermStandardWeight(frame->term) -
                            TermStandardWeight(handle->variable));
      PStackPushP(iter->term_stack, frame->term);
      SubstBacktrackToPos(subst, frame->prev_subst);
   }
   else if(frame->term)
   {
      TermLRTraversePrev(iter->term_stack, frame->term);
   }
   iter->depth--;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_free()
//
//   Free an iterator (not in use).
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static void pdt_iter_free(PDTIter_p junk)
{
   assert(!junk->entries);
   for(long i=0; i<junk->size; i++)
   {
      if(junk->frames[i].var_iter)
      {
         PStackFree(junk->frames[i].var_iter);
      }
   }
   SizeFree(junk->frames, junk->size*sizeof(PDTFrameCell));
   PStackFree(junk->term_stack);
   PDTIterCellFree(junk);
}


/*-----------------------------------------------------------------------
//
// Function: pdt_iter_alloc()
//
//   Allocate an iterator for tree.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static PDTIter_p pdt_iter_alloc(PDTree_p tree)
{
   PDTIter_p handle = PDTIterCellAlloc();

   handle->tree        = tree;
   handle->term        = NULL;
   handle->term_stack  = PStackAlloc();
   handle->size        = PDT_ITER_INIT_FRAMES;
   handle->frames      = SizeMalloc(handle->size*sizeof(PDTFrameCell));
   for(long i=0; i<handle->size; i++)
   {
      handle->frames[i].var_iter = NULL;
   }
   handle->depth       = 0;
   handle->entries     = NULL;
   handle->term_date   = SysDateCreationTime();
   handle->term_weight = LONG_MAX;
   handle->in_use      = false;

   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: pdt_node_print()
//
//   Print a PDT node (and subtrees) for debugging.
//
// Global Variables:
//
// Side Effects    :
//
/----------------------------------------------------------------------*/

void pdt_node_print(FILE* out, PDTNode_p node, Sig_p sig, int level)
{
   if(node->entries)
   {
      OrdSetIter_p trav_stack;
      OrdSet_p trav;
      ClausePos_p entry;

      fprintf(out, "%sleaf size=%ld age=%lu leaf?=%d\n", IndentStr(2*level),
              node->size_constr, node->age_constr, node->leaf);
      trav_stack = OrdSetTraverseInit(node->entries);

      while((trav = OrdSetTraverseNext(trav_stack)))
      {
         fprintf(out, "%s: ",IndentStr(2*level));
         entry = trav->key;
         ClausePrint(out, entry->clause, true);
         fprintf(out, "\n");
      }
      OrdSetTraverseExit(trav_stack);
   }
   else if(!node->leaf)
   {
      FunCode i = 0; /* Stiffle warning */
      PDTNode_p next;
      IntMapIter_p iter;

      fprintf(out, "%sinternal size=%ld age=%lu f_alts=%p, v_alts=%p, db_alts=%p, type=%d\n",
              IndentStr(2*level),
              node->size_constr,
              node->age_constr,
              node->f_alternatives,
              node->v_alternatives,
              node->db_alternatives,
              node->f_alternatives?node->f_alternatives->type:-1);

      iter = IntMapIterAlloc(node->f_alternatives, 0, LONG_MAX);
      while((next=IntMapIterNext(iter, &i)))
      {
         fprintf(out, "%sBranch(fcode) %s, %ld\n", IndentStr(2*level), SigFindName(sig, i), i);
         pdt_node_print(out, next, sig, level+1);
      }
      IntMapIterFree(iter);
      PStack_p mapiter = PStackAlloc();
      mapiter = PObjMapTraverseInit(node->v_alternatives, mapiter);
      while((next=PObjMapTraverseNext(mapiter, NULL)))
      {
         assert(next);
         fprintf(out, "%sBranch(var) ", IndentStr(2*level));
         if(TermIsFreeVar(next->variable))
         {
            fprintf(out, "%ld\n", -(next->variable->f_code));
         }
         else
         {
            TermPrint(out, next->variable, sig, DEREF_NEVER);
            fputs("\n", out);
         }
         pdt_node_print(out, next, sig, level+1);
      }
      PObjMapTraverseExit(mapiter);

      mapiter = PObjMapTraverseInit(node->db_alternatives, mapiter);
      while((next=PObjMapTraverseNext(mapiter, NULL)))
      {
         assert(next);
         assert(TermIsDBVar(next->variable));
         fprintf(out, "%sBranch(db) %ld", IndentStr(2*level), next->variable->f_code);
         pdt_node_print(out, next, sig, level+1);
      }
      PStackFree(mapiter);
   }
   else
   {
      fprintf(out, "strange. it is leaf, but has no entries.\n");
   }
}

/*---------------------------------------------------------------------*/
/*                         Exported Functions                          */
/*---------------------------------------------------------------------*/

/*-----------------------------------------------------------------------
//
// Function: PDTreeAllocWDeleter()
//
//   Allocate an empty, initialized PDTreeCell (including the
//   initial PDTNodeCell().
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

PDTree_p PDTreeAllocWDeleter(TB_p bank, Deleter deleter)
{
   PDTree_p handle;

   handle = PDTreeCellAlloc();

   handle->tree            = PDTNodeAlloc();
   handle->term_stack      = PStackAlloc();
   handle->iter_cache      = NULL;
   handle->clause_count    = 0;
   handle->node_count      = 0;
   handle->arr_storage_est = 0;
   handle->match_count     = 0;
   handle->visited_count   = 0;
   handle->bank            = bank;
   handle->deleter         = deleter;

   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: PDTreeFree()
//
//   Completely free a PDTree.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void PDTreeFree(PDTree_p tree)
{
   assert(tree);
   PDTNodeFree(tree->tree, tree->deleter);
   PStackFree(tree->term_stack);
   if(tree->iter_cache)
   {
      assert(!tree->iter_cache->in_use);
      pdt_iter_free(tree->iter_cache);
   }
   PDTreeCellFree(tree);
}


/*-----------------------------------------------------------------------
//
// Function: PDTNodeAlloc()
//
//   Return an initialized node in a PDTree.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

PDTNode_p PDTNodeAlloc(void)
{
   PDTNode_p handle;

   handle = PDTNodeCellAlloc();

   handle->f_alternatives = IntMapAlloc();
   handle->v_alternatives = NULL;
   handle->db_alternatives = NULL;
   handle->size_constr    = LONG_MAX;
   handle->age_constr     = SysDateCreationTime();
   handle->parent         = NULL;
   handle->ref_count      = 0;
   handle->entries        = NULL;
   handle->variable       = NULL;
   handle->leaf           = true;

   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: PDTNodeFree()
//
//   Free a PDTreeNode (including all referenced term positions.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void PDTNodeFree(PDTNode_p tree, Deleter deleter)
{
   FunCode      i;
   IntMapIter_p iter;
   ClausePos_p  tmp;
   PDTNode_p     subtree;

   iter = IntMapIterAlloc(tree->f_alternatives, 0, LONG_MAX);
   while((subtree = IntMapIterNext(iter, &i)))
   {
      assert(subtree);
      PDTNodeFree(subtree, deleter);
   }
   IntMapIterFree(iter);
   PStack_p objmap_iter = PStackAlloc();
   objmap_iter = PObjMapTraverseInit(tree->v_alternatives, objmap_iter);
   while((subtree=PObjMapTraverseNext(objmap_iter, NULL)))
   {
      assert(subtree);
      PDTNodeFree(subtree, deleter);
   }
   PObjMapTraverseExit(objmap_iter);
   PObjMapFree(tree->v_alternatives);
   objmap_iter = PObjMapTraverseInit(tree->db_alternatives, objmap_iter);
   while((subtree=PObjMapTraverseNext(objmap_iter, NULL)))
   {
      assert(subtree);
      PDTNodeFree(subtree, deleter);
   }
   PObjMapTraverseExit(objmap_iter);
   PObjMapFree(tree->db_alternatives);
   while(tree->entries)
   {
      tmp = OrdSetExtractFirst(&tree->entries);
      ClausePosCellFreeWDeleter(tmp, deleter);
   }
   PStackFree(objmap_iter);
   pdtree_default_cell_free(tree);
}


/*-----------------------------------------------------------------------
//
// Function: TermLRTraverseInit()
//
//   Initialize a stack for term traversal.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

void TermLRTraverseInit(PStack_p stack, Term_p term)
{
   PStackReset(stack);
   PStackPushP(stack, term);
}


/*-----------------------------------------------------------------------
//
// Function: TermLRTraverseNext()
//
//   Return the next term node in LR-ordering and update the
//   stack. Return NULL if term traveral is complete.
//
// Global Variables: -
//
// Side Effects    : Stack changes
//
/----------------------------------------------------------------------*/

Term_p TermLRTraverseNext(PStack_p stack)
{
   int    i;
   Term_p handle;

   if(PStackEmpty(stack))
   {
      return NULL;
   }
   handle = PStackPopP(stack);
   // applied variables are not getting destructed
   if(!TermIsTopLevelFreeVar(handle))
   {
      // phony DB variable gets skipped over for lambdas
      // and the head DB variable gets skipped for applied db vars
      for(i = handle->arity-1;
          i >= (TermIsLambda(handle) || TermIsAppliedDBVar(handle)) ? 1 : 0; i--)
      {
         PStackPushP(stack, handle->args[i]);
      }
   }

   return handle;
}


/*-----------------------------------------------------------------------
//
// Function: TermLRTraversePrev()
//
//   Undo a TermLRTraverseNext() operation by replacing terms args on
//   the stack with term.
//
// Global Variables: -
//
// Side Effects    : Stack changes
//
/----------------------------------------------------------------------*/

Term_p TermLRTraversePrev(PStack_p stack, Term_p term)
{
   Term_p tmp;
   int    i;

   for(i = (TermIsLambda(term) || TermIsAppliedDBVar(term) ? 1 : 0);
       i < term->arity; i++)
   {
      tmp = PStackPopP(stack);
      UNUSED(tmp); assert(tmp == term->args[i]);
   }
   PStackPushP(stack, term);

   return term;
}



/*-----------------------------------------------------------------------
//
// Function: PDTreeInsert()
//
//   Insert a new demodulator into the tree.
//
// Global Variables: -
//
// Side Effects    : Changes index
//
/----------------------------------------------------------------------*/

bool PDTreeInsert(PDTree_p tree, ClausePos_p demod_side)
{
   Term_p term;

   assert(demod_side);
   term = ClausePosGetSide(demod_side);
   bool ans = PDTreeInsertTerm(tree, term, demod_side, true);
   return ans;
}

/*-----------------------------------------------------------------------
//
// Function: PDTreeInsertTerm()
//
//   Insert a new term into the tree, possibly storing data in the leaf.
//
// Global Variables: -
//
// Side Effects    : Changes index
//
/----------------------------------------------------------------------*/

bool PDTreeInsertTerm(PDTree_p tree, Term_p term, ClausePos_p demod_side,
                      bool store_data)
{
   Term_p    curr;
   PDTNode_p node, *next;
   bool      res;
   long      weight;
   SysDate   date;

   assert(tree);
   assert(tree->tree);
   assert(!TermIsBetaReducible(term));

   term = pdt_index_term(term);

   TermLRTraverseInit(tree->term_stack, term);
   node   = tree->tree;
   weight = TermStandardWeight(term);
   date   = (demod_side && demod_side->clause)?
      demod_side->clause->date : SysDateCreationTime();
   pdt_node_constr_insert(node, weight, date);
   node->ref_count++;

   curr = TermLRTraverseNext(tree->term_stack);

   while(curr)
   {
      /* printf("Inserting: "); */
      /* TermPrint(stdout, curr, tree->bank->sig, DEREF_NEVER); */
      /* printf("\n"); */

      next = pdt_select_alt_ref(tree, node, curr);

      if(!(*next))
      {
         *next = PDTNodeAlloc();
         node->leaf = false;
         assert(!TermIsTopLevelAnyVar(curr) || node->v_alternatives || node->db_alternatives);

         // initally PObjMaps for v and db alternatives are null
         tree->arr_storage_est += (IntMapStorage((*next)->f_alternatives));
         (*next)->parent = node;
         tree->node_count++;// applied variables are not getting destructed
         if(TermIsTopLevelAnyVar(curr))
         {
            (*next)->variable = TermIsAppliedDBVar(curr) ? curr->args[0] : curr;
         }
      }
      node = *next;
      //assert(!node->variable || (TermIsFreeVar(curr) && node->variable->type == curr->type));
      pdt_node_constr_insert(node, weight, date);
      node->ref_count++;
      curr = TermLRTraverseNext(tree->term_stack);
   }
   assert(node);
   if (store_data)
   {
      res = OrdSetStore(&(node->entries), demod_side);
      UNUSED(res); assert(res);
   }
   tree->clause_count++;
#ifdef PDT_VERIFY_CONSTRAINTS
   /* Trees without stored data (e.g. for term weights) are not
      searched, their constraints cannot be recomputed */
   assert(!store_data || PDTreeVerifyConstraints(tree));
#endif
   return true;
}

/*-----------------------------------------------------------------------
//
// Function: PDTreeMatchPrefix()
//
//   Match the term against the tree and count matches/mismatches. Return
//   the last matched node. The term is in the tree iff remains == 0.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

PDTNode_p PDTreeMatchPrefix(PDTree_p tree, Term_p term,
   long* matched, long* remains)
{
   Term_p    curr;
   PDTNode_p node, last, next;

   assert(tree);
   assert(tree->tree);

   *matched = 0;
   *remains = 0;
   TermLRTraverseInit(tree->term_stack, term);
   node = tree->tree;
   last = node;
   curr = TermLRTraverseNext(tree->term_stack);
   while (curr)
   {
      if (!node)
      {
         (*remains)++;
      }
      else
      {
         next = pdt_select_next(tree, node, curr);
         if (!(next))
         {
            (*remains)++;
            node = NULL;
         }
         else {
            (*matched)++;
            node = next;
            last = node;
         }
      }
      curr = TermLRTraverseNext(tree->term_stack);
   }

   return last;
}

/*-----------------------------------------------------------------------
//
// Function: PDTreeDelete()
//
//   Delete all index entries of clause indexed by term from
//   tree. Return number of entries deleted.
//
// Global Variables: -
//
// Side Effects    : Changes index
//
/----------------------------------------------------------------------*/

long PDTreeDelete(PDTree_p tree, Term_p term, Clause_p clause)
{
   long res=0, weight;
   Term_p    curr;
   PDTNode_p node, prev, *next;

   assert(tree);
   assert(tree->tree);
   assert(term);
   assert(clause);
   assert(!TermIsBetaReducible(term));

   term   = pdt_index_term(term);
   weight = TermStandardWeight(term);

   PStack_p  del_stack = PStackAlloc();
   TermLRTraverseInit(tree->term_stack, term);
   node = tree->tree;
   curr = TermLRTraverseNext(tree->term_stack);

   while(node && curr)
   {
      next = pdt_select_alt_ref(tree, node, curr);
      assert(next);
      PStackPushP(del_stack, curr);

      node = *next;
      // assert(node);
      curr = TermLRTraverseNext(tree->term_stack);
   }

   if (node)
   {
      res = delete_clause_entries(&(node->entries), clause, tree->deleter);
      assert(res);

      pdt_node_constr_delete(node, weight, clause->date);

      Term_p del_term;
      while(node->parent)
      {
         prev = node->parent;
         del_term = PStackPopP(del_stack);
         node->ref_count -= res;
         if(!node->ref_count)
         {
            tree->arr_storage_est -= (IntMapStorage(node->f_alternatives));

            tree->node_count--;
            if(TermIsTopLevelAnyVar(del_term) || TermIsLambda(del_term))
            {
               PObjMap_p* to_del =
                  TermIsTopLevelFreeVar(del_term) ? &(prev->v_alternatives) :
                                                   &(prev->db_alternatives);
               void* deleted =
                  PObjMapExtract(to_del,
                                 (TermIsLambda(del_term) || TermIsAppliedDBVar(del_term))
                                    ? del_term->args[0] : del_term,
                                 pdt_alt_key_cmp);
               UNUSED(deleted); assert(deleted);
               tree->arr_storage_est -= SizeOfPObjNode();
            }
            else
            {
               tree->arr_storage_est -= IntMapStorage(node->f_alternatives);
               void* deleted = IntMapDelKey(prev->f_alternatives, del_term->f_code);
               UNUSED(deleted); assert(deleted);
               tree->arr_storage_est += IntMapStorage(node->f_alternatives);
            }
            pdtree_default_cell_free(node);
         }
         else if(node->ref_count == OrdSetCardinality(node->entries))
         {
            node->leaf = true;
         }
         node = prev;

         pdt_node_constr_delete(node, weight, clause->date);
      }
   }
   else
   {
      PStackReset(tree->term_stack);
   }
   PStackFree(del_stack);
   tree->clause_count-=res;

   /* printf("...removed\n"); */

#ifdef PDT_VERIFY_CONSTRAINTS
   assert(PDTreeVerifyConstraints(tree));
#endif
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: PDTreeSearchStart()
//
//   Start a search of tree for generalizations of term (indexed terms
//   that match it) with indexed clauses older than age_constr (unless
//   it is PDTREE_IGNORE_NF_DATE). If prefer_general, variable
//   alternatives are tried before symbol alternatives. Return the
//   iterator, to be released with PDTreeSearchEnd(). The tree keeps
//   one iterator for reuse; nested searches of the same tree get
//   their own.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

PDTIter_p PDTreeSearchStart(PDTree_p tree, Term_p term, SysDate age_constr,
                            bool prefer_general)
{
   PDTIter_p iter;

   if(!tree->iter_cache)
   {
      tree->iter_cache = pdt_iter_alloc(tree);
   }
   iter = tree->iter_cache->in_use? pdt_iter_alloc(tree) : tree->iter_cache;
   iter->in_use = true;

   term = pdt_index_term(term);

   if(prefer_general)
   {
      iter->order[0] = TRAVERSING_SYMBOLS;
      iter->order[1] = TRAVERSING_VARIABLES;
   }
   else
   {
      iter->order[0] = TRAVERSING_VARIABLES;
      iter->order[1] = TRAVERSING_SYMBOLS;
   }
   TermLRTraverseInit(iter->term_stack, term);
   iter->depth = 0;
   pdt_iter_push(iter, tree->tree, NULL, 0);
   iter->entries     = NULL;
   iter->term        = term;
   iter->term_date   = age_constr;
   assert(TermStandardWeight(term) == TermWeight(term,DEFAULT_VWEIGHT,DEFAULT_FWEIGHT));
   iter->term_weight = TermStandardWeight(term);
   tree->match_count++;

   return iter;
}


/*-----------------------------------------------------------------------
//
// Function: PDTreeSearchEnd()
//
//   End a search and release its iterator.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void PDTreeSearchEnd(PDTIter_p iter)
{
   assert(iter->in_use);

   if(iter->entries)
   {
      OrdSetTraverseExit(iter->entries);
      iter->entries = NULL;
   }
   iter->term   = NULL;
   iter->depth  = 0;
   iter->in_use = false;
   if(iter != iter->tree->iter_cache)
   {
      pdt_iter_free(iter);
   }
}


/*-----------------------------------------------------------------------
//
// Function: PDTIterNextLeaf()
//
//   Find the next node with entries that the query term reaches
//   (completely consumed), extending subst to the matching
//   substitution. Return it, or NULL if the search is finished.
//
// Global Variables: -
//
// Side Effects    : Changes iter, subst
//
/----------------------------------------------------------------------*/

PDTNode_p PDTIterNextLeaf(PDTIter_p iter, Subst_p subst)
{
   PDTFrame_p frame;

   while(iter->depth)
   {
      frame = pdt_iter_top(iter);
      // if it is FOL problem, then if it has entries it is a leaf
      assert(problemType == PROBLEM_HO || !frame->node->entries ||
             frame->node->leaf);
      if(!pdt_iter_verify_node_constr(iter) || (frame->state == DONE))
      {
         pdt_iter_backtrack(iter, subst);
      }
      else if(frame->node->leaf && PStackEmpty(iter->term_stack)) /* Leaf node */
      {
         assert(frame->node->entries);
         frame->state = DONE;
         break;
      }
      else
      {
         pdt_iter_forward(iter, subst);
         if(iter->depth && pdt_iter_top(iter)->node->entries &&
            PStackEmpty(iter->term_stack))
         {
            // take clauses from this node
            break;
         }
      }
   }
   return iter->depth? pdt_iter_top(iter)->node : NULL;
}


/*-----------------------------------------------------------------------
//
// Function: PDTIterNextDemodulator()
//
//   Return the next matching clause position of the search, or NULL
//   if there is none. subst is extended to the matching
//   substitution.
//
// Global Variables: -
//
// Side Effects    : Changes iter, subst
//
/----------------------------------------------------------------------*/

ClausePos_p PDTIterNextDemodulator(PDTIter_p iter, Subst_p subst)
{
   OrdSet_p res_cell = NULL;

   while(iter->depth)
   {
      if(iter->entries)
      {
         res_cell = OrdSetTraverseNext(iter->entries);
         if(res_cell)
         {
            return res_cell->key;
         }
         else
         {
            OrdSetTraverseExit(iter->entries);
            iter->entries = NULL;
         }
      }
      PDTIterNextLeaf(iter, subst);
      if(iter->depth)
      {
         iter->entries = OrdSetTraverseInit(pdt_iter_top(iter)->node->entries);
      }
   }

   return NULL;
}


/*-----------------------------------------------------------------------
//
// Function: PDTreeVerifyConstraints()
//
//   Check that all clean cached size and age constraints in tree are
//   exact (for debugging; this traverses the whole tree). Only
//   meaningful for trees that store entries. With
//   -DPDT_VERIFY_CONSTRAINTS, it is asserted after every insertion
//   and deletion.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool PDTreeVerifyConstraints(PDTree_p tree)
{
   bool ok = true;

   pdt_node_verify_constr(tree->tree, PDT_SIZE_CONSTR, &ok);
   pdt_node_verify_constr(tree->tree, PDT_AGE_CONSTR, &ok);

   return ok;
}


/*-----------------------------------------------------------------------
//
// Function: PDTreePrint()
//
//   Print a PD tree in human-readable form (for debugging).
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

void PDTreePrint(FILE* out, PDTree_p tree)
{
   pdt_node_print(out, tree->tree, tree->bank->sig, 0);
}


/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
