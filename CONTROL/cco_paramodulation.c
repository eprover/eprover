/*-----------------------------------------------------------------------

File  : cco_paramodulation.c

Author: Stephan Schulz

Contents

  Controling paramodulation inferences.

  Copyright 1998, 1999 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

Changes

<1> Mon Jun  8 18:26:14 MET DST 1998
    New

-----------------------------------------------------------------------*/

#include "cco_paramodulation.h"
#include <cte_ho_csu.h>



/*---------------------------------------------------------------------*/
/*                        Global Variables                             */
/*---------------------------------------------------------------------*/

/* Unification attempts with candidates from the paramodulation
   indices, and those that found at least one unifier. */
unsigned long PMUnifAttempts  = 0;
unsigned long PMUnifSuccesses = 0;


/*---------------------------------------------------------------------*/
/*                      Forward Declarations                           */
/*---------------------------------------------------------------------*/


/*---------------------------------------------------------------------*/
/*                         Internal Functions                          */
/*---------------------------------------------------------------------*/

/*-----------------------------------------------------------------------
//
// Function: find_unifiable_occs()
//
//   Push the subterm occurrences (SubtermOcc_p) of all terms in index
//   that may unify with term onto occs, sorted by
//   CmpSubtermOccRefs(). The index returns them grouped by
//   fingerprint, in an order that depends on the fingerprint
//   function. Sorting makes the order of paramodulation partners (and
//   hence the search) independent of it. Term entry numbers are
//   canonical, since backward rewriting creates new terms in an
//   index-independent order, too (see
//   find_rewritable_clauses_indexed() in ccl_rewrite.c).
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static void find_unifiable_occs(OverlapIndex_p index, Term_p term,
                                PStack_p occs)
{
   PStack_p      candidates = PStackAlloc();
   PStack_p      iterstack;
   SubtermTree_p termtree;
   PObjTree_p    cell;

   FPIndexFindUnifiable(index, term, candidates);
   while(!PStackEmpty(candidates))
   {
      termtree = PStackPopP(candidates);
      iterstack = PTreeTraverseInit(termtree);
      while((cell = PTreeTraverseNext(iterstack)))
      {
         PStackPushP(occs, cell->key);
      }
      PTreeTraverseExit(iterstack);
   }
   PStackFree(candidates);
   PStackSort(occs, CmpSubtermOccRefs);
}



/*-----------------------------------------------------------------------
//
// Function: sim_paramod_q()
//
//   Given frompos (instantiated) and pm_type, determine wether to use
//   normal, simultaneous or super-simultaneois paramodulation.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static ParamodulationType sim_paramod_q(OCB_p ocb, ClausePos_p frompos,
                                        ParamodulationType pm_type)
{
   ParamodulationType res = ParamodPlain;
   Term_p max_side, rep_side;

   switch(pm_type)
   {
   case ParamodPlain:
         break;
   case ParamodSim:
   case ParamodSuperSim:
         res = pm_type;
         break;
   case ParamodOrientedSim:
         res = EqnIsOriented(frompos->literal)?ParamodSim:ParamodPlain;
         break;
   case ParamodOrientedSuperSim:
         res = EqnIsOriented(frompos->literal)?ParamodSuperSim:ParamodPlain;
         break;
   case ParamodDecreasingSim:
         max_side = ClausePosGetSide(frompos);
         rep_side = ClausePosGetOtherSide(frompos);
         res = TOGreater(ocb, max_side, rep_side, DEREF_ALWAYS, DEREF_ALWAYS)?
            ParamodSim:ParamodPlain;
         break;
   case ParamodSizeDecreasingSim:
         max_side = ClausePosGetSide(frompos);
         rep_side = ClausePosGetOtherSide(frompos);
         /* This should probably be instantiated weight... */
         res = (TermStandardWeight(max_side)>TermStandardWeight(rep_side))?
            ParamodSim:ParamodPlain;
         break;
   default:
         assert(false && "Unknown paramodulation type");
         break;
   }
   return res;
}

/*-----------------------------------------------------------------------
//
// Function: variable_paramod()
//
//   Perform paramodulation or simulated paramodulation as
//   requested. Return result (if any)
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static Clause_p variable_paramod(TB_p bank, OCB_p ocb, ClausePos_p from,
                          ClausePos_p into, VarBank_p freshvars,
                          ParamodulationType pm_type, InfType *inf)
{
   Clause_p paramod = NULL;

   switch(sim_paramod_q(ocb, from, pm_type))
   {
   case ParamodSim:
         paramod = ClauseOrderedSimParamod(bank, ocb, from, into,
                                           freshvars);
         *inf = inf_sim_paramod;
         break;
   case ParamodSuperSim:
         paramod = ClauseOrderedSuperSimParamod(bank, ocb, from, into,
                                                freshvars);
         *inf = inf_sim_paramod;
         break;
   case ParamodPlain:
         paramod = ClauseOrderedParamod(bank, ocb, from, into,
                                        freshvars);
         *inf = inf_paramod;
         break;
   default:
         assert(false && "Unexpected paramodulation type");
         break;

   }
   return paramod;
}


/*-----------------------------------------------------------------------
//
// Function: update_clause_info()
//
//   Given a (newly generated) paramodulant and the two "real"
//   parents, update meta-information.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static void update_clause_info(Clause_p child,
                               Clause_p parent1, Clause_p parent2)
{
   child->proof_size  = ProofSizeInf(parent1->proof_size, parent2->proof_size);
   child->proof_depth = MAX(parent1->proof_depth, parent2->proof_depth)+1;
   ClauseSetTPTPType(child, ClauseQueryTPTPType(parent1));

   ClauseSetProp(child,
                 ClauseGiveProps(parent1, CPIsSOS)|
                 ClauseGiveProps(parent2, CPIsSOS));

   if(parent1!=parent2)
   {
      ClauseSetTPTPType(child,
                        TPTPTypesCombine(
                           ClauseQueryTPTPType(parent1),
                           ClauseQueryTPTPType(parent2)));
   }
}



/*---------------------------------------------------------------------*/
/*                    Local "into-paramod functions                    */
/*---------------------------------------------------------------------*/



/*-----------------------------------------------------------------------
//
// Function: compute_into_pm_pos_clause()
//
//   Compute all paramodulations from pminfo->from* into the clause
//   and positions described by into_clause_pos. Return number of such
//   clauses.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static long compute_into_pm_pos_clause(ParamodInfo_p pminfo,
                                       ClauseTPos_p into_clause_pos,
                                       ClauseSet_p store,
                                       ParamodulationType pm_type)
{
   long res = 0;
   PStack_p iterstack;
   NumTree_p cell;
   Term_p    lside, rside;
   Clause_p  clause;

   pminfo->into = into_clause_pos->clause;

   iterstack = NumTreeTraverseInit(into_clause_pos->pos);
   while ((cell = NumTreeTraverseNext(iterstack)))
   {
      clause = NULL;
      pminfo->into_cpos = cell->key;
#ifdef NEVER_DEFINED
      if((pminfo->new_orig == pminfo->into)
         &&(pminfo->into_cpos == pminfo->from_cpos))
      {
         /* Optimization for the case that from and into are the same
            - consider only those where into_pos != from_pos ("=" results
            in a tautology. Note that for
            the _from_ case, we can discard the c/c case completely
            (or can we?) */
         break;
      } - this is wrong for the case of unbound variables! */
#endif
      pminfo->into_pos  = UnpackClausePos(cell->key, pminfo->into);
      lside = ClausePosGetSide(pminfo->into_pos);
      rside = ClausePosGetOtherSide(pminfo->into_pos);

      if((EqnIsOriented(pminfo->into_pos->literal)
          ||!TOGreater(pminfo->ocb, rside, lside, DEREF_ALWAYS, DEREF_ALWAYS))
         &&
         ((EqnIsPositive(pminfo->into_pos->literal)&&
           EqnListEqnIsStrictlyMaximal(pminfo->ocb,
                                       pminfo->into->literals,
                                       pminfo->into_pos->literal))
     ||
          (EqnIsNegative(pminfo->into_pos->literal)
           &&
           EqnListEqnIsMaximal(pminfo->ocb,
                               pminfo->into->literals,
                               pminfo->into_pos->literal))))
      {
         /* printf(COMCHAR" compute_into_pm_pos_clause\n");  */
         clause = ClauseParamodConstruct(pminfo, pm_type);
         if(clause)
         {
            ClauseSetInsert(store, clause);
            res++;
            update_clause_info(clause, pminfo->into, pminfo->new_orig);
            DocClauseCreationDefault(clause,
                                     pm_type==ParamodPlain?inf_paramod:inf_sim_paramod,
                                     pminfo->into,
                                     pminfo->new_orig);
            DerivationCode dc = pm_type==ParamodPlain?DCParamod:DCSimParamod;
            if(pminfo->subst_is_ho)
            {
               dc = DPSetIsHO(dc);
            }
            ClausePushDerivation(clause, dc,
                                 pminfo->into, pminfo->new_orig);
         }
      }
      ClausePosFree(pminfo->into_pos);
      if(clause && pm_type!=ParamodPlain)
      {
         break;
      }
   }
   NumTreeTraverseExit(iterstack);

   return res;
}


/*-----------------------------------------------------------------------
//
// Function: compute_into_pm_pos_term()
//
//   Compute all paramodulations from clause with clause|pos = term,
//   term is the LHS for the overlap, into clauses in into_clauses.
//
// Global Variables: -
//
// Side Effects    : Memory operations.
//
/----------------------------------------------------------------------*/

static long compute_pos_into_pm_term(ParamodInfo_p pminfo,
                                     ParamodulationType type,
                                     Term_p olterm,
                                     SubtermOcc_p into_clauses,
                                     ClauseSet_p store)
{
   long               res = 0;
   PStack_p           iterstack;
   PObjTree_p         cell;
   Subst_p            subst = SubstAlloc();
   Term_p             max_side, rep_side;
   ParamodulationType sim_pm;
   bool               unified = false;

   /*printf("\n@i %ld\n", DebugCount); */
   PMUnifAttempts++;
   CSUIterator_p unif_iter =
      CSUIterInit(olterm, into_clauses->term, subst, pminfo->bank);
   while(NextCSUElement(unif_iter))
   {
      unified = true;
      max_side = ClausePosGetSide(pminfo->from_pos);
      rep_side = ClausePosGetOtherSide(pminfo->from_pos);
      pminfo->subst_is_ho = SubstHasHOBinding(subst);

      if((EqnIsOriented(pminfo->from_pos->literal) ||
          !TOGreater(pminfo->ocb, rep_side, max_side, DEREF_ALWAYS,
                     DEREF_ALWAYS))
         &&
         EqnListEqnIsStrictlyMaximal(pminfo->ocb,
                 pminfo->from->literals,
                 pminfo->from_pos->literal))
      {
         /* printf("compute_pos_into_pm_term() oc ok\n"); */
         sim_pm = sim_paramod_q(pminfo->ocb, pminfo->from_pos, type);
         /* Iterate over all the into-clauses   */
         iterstack = PTreeTraverseInit(into_clauses->pl.pos.clauses);
         while ((cell = PTreeTraverseNext(iterstack)))
         {
            res += compute_into_pm_pos_clause(pminfo, cell->key,
                                              store, sim_pm);
         }
         PTreeTraverseExit(iterstack);
      }
   }
   PMUnifSuccesses += unified;
   CSUIterDestroy(unif_iter);
   SubstDelete(subst);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: compute_pos_into_pm()
//
//   Compute all paramodulations from clause with clause|pos = term,
//   term is the LHS for the overlap, into clauses in into_index.
//
// Global Variables: -
//
// Side Effects    : Memory operations.
//
/----------------------------------------------------------------------*/

static long compute_pos_into_pm(ParamodInfo_p pminfo,
                                ParamodulationType type,
                                Term_p olterm,
                                OverlapIndex_p into_index,
                                ClauseSet_p store)
{
   long          res = 0;
   PStack_p      occs = PStackAlloc();
   PStackPointer i;

   find_unifiable_occs(into_index, olterm, occs);
   for(i=0; i<PStackGetSP(occs); i++)
   {
      res += compute_pos_into_pm_term(pminfo, type, olterm,
                                      PStackElementP(occs, i), store);
   }
   PStackFree(occs);
   return res;
}



/*---------------------------------------------------------------------*/
/*                    Local "from-paramod functions                    */
/*---------------------------------------------------------------------*/


/*-----------------------------------------------------------------------
//
// Function: into_pos_eligible()
//
//   Return true if pos (in pminfo->into) satisfies the ordering
//   constraints for an into-position under the current substitution.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static bool into_pos_eligible(ParamodInfo_p pminfo, ClausePos_p pos)
{
   Term_p max_side = ClausePosGetSide(pos);
   Term_p min_side = ClausePosGetOtherSide(pos);

   return (EqnIsOriented(pos->literal) ||
           !TOGreater(pminfo->ocb, min_side, max_side,
                      DEREF_ALWAYS, DEREF_ALWAYS))
      &&
      ((EqnIsPositive(pos->literal) &&
        EqnListEqnIsStrictlyMaximal(pminfo->ocb,
                                    pminfo->into->literals,
                                    pos->literal))
       ||
       (EqnIsNegative(pos->literal) &&
        EqnListEqnIsMaximal(pminfo->ocb,
                            pminfo->into->literals,
                            pos->literal)));
}


/*-----------------------------------------------------------------------
//
// Function: compute_from_pm_pos_clause()
//
//   Compute all paramodulations into pminfo->into from the clause
//   and positions described by from_clause_pos. The into-positions
//   are the ones in into_cpos/into_pos selected by eligible (all
//   positions of the same term). A simultaneous paramodulant replaces
//   all occurrences of the term, so it is the same for all of
//   them and only computed once. Return number of clauses generated.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static long compute_from_pm_pos_clause(ParamodInfo_p pminfo,
                                       ParamodulationType type,
                                       ClauseTPos_p from_clause_pos,
                                       PStack_p into_cpos,
                                       PStack_p into_pos,
                                       PStack_p eligible,
                                       ClauseSet_p store)
{
   long res = 0;
   PStack_p iterstack;
   NumTree_p cell;
   Term_p    lside, rside;
   Clause_p  clause;
   ParamodulationType pm_type;
   PStackPointer i, k;

   pminfo->from = from_clause_pos->clause;
   if(pminfo->new_orig == pminfo->from)
   {
      /* Optimization for the case that from and into are the same
       * - these are already handled in the "into" case */
      return 0;
   }

   iterstack = NumTreeTraverseInit(from_clause_pos->pos);
   while ((cell = NumTreeTraverseNext(iterstack)))
   {
      pminfo->from_cpos = cell->key;
      pminfo->from_pos  = UnpackClausePos(cell->key, pminfo->from);
      pm_type = sim_paramod_q(pminfo->ocb, pminfo->from_pos, type);
      lside = ClausePosGetSide(pminfo->from_pos);
      rside = ClausePosGetOtherSide(pminfo->from_pos);

      if((EqnIsOriented(pminfo->from_pos->literal)
          ||!TOGreater(pminfo->ocb, rside, lside, DEREF_ALWAYS, DEREF_ALWAYS))
         &&
         (EqnListEqnIsStrictlyMaximal(pminfo->ocb,
                                      pminfo->from->literals,
                                      pminfo->from_pos->literal)))
      {
         for(i=0; i<PStackGetSP(eligible); i++)
         {
            k = PStackElementInt(eligible, i);
            pminfo->into_cpos = PStackElementInt(into_cpos, k);
            pminfo->into_pos  = PStackElementP(into_pos, k);

            clause = ClauseParamodConstruct(pminfo, pm_type);
            if(clause)
            {
               ClauseSetInsert(store, clause);
               res++;
               update_clause_info(clause, pminfo->from, pminfo->new_orig);
               DocClauseCreationDefault(clause,
                                        pm_type?inf_sim_paramod:inf_paramod,
                                        pminfo->new_orig,
                                        pminfo->from);
               DerivationCode dc = pm_type?DCSimParamod:DCParamod;
               if(pminfo->subst_is_ho)
               {
                  dc = DPSetIsHO(dc);
               }
               ClausePushDerivation(clause, dc,
                                    pminfo->new_orig, pminfo->from);
               if(pm_type != ParamodPlain)
               {
                  break;
               }
            }
         }
      }
      ClausePosFree(pminfo->from_pos);
   }
   NumTreeTraverseExit(iterstack);
   pminfo->into_pos = NULL;

   return res;
}


/*-----------------------------------------------------------------------
//
// Function: compute_pos_from_pm_term()
//
//   Compute all paramodulations into pminfo->into at the positions
//   into_cpos/into_pos (all occurrences of olterm, the LHS for the
//   overlap) from clauses in from_clauses.
//
// Global Variables: -
//
// Side Effects    : Memory operations.
//
/----------------------------------------------------------------------*/

static long compute_pos_from_pm_term(ParamodInfo_p pminfo,
                                     ParamodulationType type,
                                     Term_p olterm,
                                     SubtermOcc_p from_clauses,
                                     PStack_p into_cpos,
                                     PStack_p into_pos,
                                     ClauseSet_p store)
{
   long             res = 0;
   PStack_p         iterstack;
   PObjTree_p       cell;
   Subst_p          subst = SubstAlloc();
   PStack_p         eligible = PStackAlloc();
   PStackPointer    k;

   bool             unified = false;

   PMUnifAttempts++;
   CSUIterator_p unif_iter =
      CSUIterInit(olterm, from_clauses->term, subst, pminfo->bank);
   while(NextCSUElement(unif_iter))
   {
      unified = true;
      pminfo->subst_is_ho = SubstHasHOBinding(subst);

      PStackReset(eligible);
      for(k=0; k<PStackGetSP(into_pos); k++)
      {
         if(into_pos_eligible(pminfo, PStackElementP(into_pos, k)))
         {
            PStackPushInt(eligible, k);
         }
      }
      if(!PStackEmpty(eligible))
      {
         /* Iterate over all the from-clauses   */
         iterstack = PTreeTraverseInit(from_clauses->pl.pos.clauses);
         while ((cell = PTreeTraverseNext(iterstack)))
         {
            res += compute_from_pm_pos_clause(pminfo, type, cell->key,
                                              into_cpos, into_pos,
                                              eligible, store);
         }
         PTreeTraverseExit(iterstack);
      }
   }
   PMUnifSuccesses += unified;
   CSUIterDestroy(unif_iter);
   SubstDelete(subst);
   PStackFree(eligible);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: compute_pos_from_pm()
//
//   Compute all paramodulations into pminfo->into at the positions
//   into_cpos/into_pos (all occurrences of olterm, the LHS for the
//   overlap) from clauses in from_index.
//
// Global Variables: -
//
// Side Effects    : Memory operations.
//
/----------------------------------------------------------------------*/

static long compute_pos_from_pm(ParamodInfo_p pminfo,
                                ParamodulationType type,
                                Term_p olterm,
                                PStack_p into_cpos,
                                PStack_p into_pos,
                                OverlapIndex_p from_index,
                                ClauseSet_p store)
{
   long          res = 0;
   PStack_p      occs = PStackAlloc();
   PStackPointer i;

   find_unifiable_occs(from_index, olterm, occs);
   for(i=0; i<PStackGetSP(occs); i++)
   {
      res += compute_pos_from_pm_term(pminfo, type, olterm,
                                      PStackElementP(occs, i),
                                      into_cpos, into_pos, store);
   }
   PStackFree(occs);
   return res;
}


/*---------------------------------------------------------------------*/
/*                         Exported Functions                          */
/*---------------------------------------------------------------------*/


/*-----------------------------------------------------------------------
//
// Function: ComputeClauseClauseParamodulants()
//
//   Compute all (simultaneous) paramodulants between clause and with,
//   with terms from bank, and put them into store. Returns number of
//   paramodulants.
//
// Global Variables: -
//
// Side Effects    : As above...
//
/----------------------------------------------------------------------*/

long ComputeClauseClauseParamodulants(OCB_p ocb, Clause_p
                                      clause, Clause_p parent_alias,
                                      Clause_p with, ClauseSet_p
                                      store, VarBank_p freshvars,
                                      ParamodulationType pm_type)
{
   TB_p bank = ClauseGetBank(clause);
   Clause_p    paramod;
   Term_p      test;
   ClausePos_p pos1, pos2;
   long        paramod_count = 0;
   InfType     inf_type = inf_noinf;


   assert(EqnListQueryPropNumber(clause->literals, EPIsMaximal));
   assert(EqnListQueryPropNumber(clause->literals, EPIsMaximal)
          ==
          EqnListQueryPropNumber(parent_alias->literals, EPIsMaximal));
   assert(EqnListQueryPropNumber(with->literals, EPIsMaximal));

   if(ClauseQueryProp(clause, CPNoGeneration)||
      ClauseQueryProp(with, CPNoGeneration))
   {
      return 0;
   }

   pos1 = ClausePosAlloc();
   pos2 = ClausePosAlloc();

   test = ClausePosFirstParamodPair(clause, pos1, with, pos2,
                                    false, pm_type != ParamodPlain);
   while(test)
   {
      assert(TermPosIsTopPos(pos1->pos));

      /* printf("\n@i %ld\n", DebugCount); */
      paramod = variable_paramod(bank, ocb, pos1, pos2,
                                 freshvars, pm_type, &inf_type);

      if(paramod)
      {
         paramod_count++;
         paramod->proof_size  =
       ProofSizeInf(parent_alias->proof_size, with->proof_size);
         paramod->proof_depth = MAX(parent_alias->proof_depth,
                                    with->proof_depth)+1;
         ClauseSetTPTPType(paramod,
                           ClauseQueryTPTPType(parent_alias));
         ClauseSetProp(paramod,
                       ClauseGiveProps(parent_alias, CPIsSOS)|
                       ClauseGiveProps(with, CPIsSOS));
         if(parent_alias!=with)
         {
            ClauseSetTPTPType(paramod,
                              TPTPTypesCombine(
                                 ClauseQueryTPTPType(paramod),
                                 ClauseQueryTPTPType(with)));
         }
         DocClauseCreationDefault(paramod, inf_type, with,
                                  parent_alias);
         ClausePushDerivation(paramod,
                         inf_type==inf_sim_paramod?DCSimParamod:DCParamod,
                              with, parent_alias);
         ClauseSetInsert(store, paramod);
      }
      test = ClausePosNextParamodPair(pos1, pos2, false, pm_type != ParamodPlain);
   }
   /* Paramod clause into with - no top positions this time ;-) */

   if(parent_alias==with)
   {
      /* Both clauses are identical, i.e. both cases are
         symmetric. Ergo do nothing... */
   }
   else
   {
      test = ClausePosFirstParamodPair(with, pos1, clause, pos2, true,
                                       pm_type != ParamodPlain);

      while(test)
      {
         assert(TermPosIsTopPos(pos1->pos));
         /*printf("\n@f %ld\n", DebugCount);*/
         paramod = variable_paramod(bank, ocb, pos1, pos2,
                                    freshvars, pm_type, &inf_type);
         if(paramod)
         {
            paramod_count++;
            paramod->proof_size  =
               ProofSizeInf(parent_alias->proof_size, with->proof_size);
            paramod->proof_depth = MAX(parent_alias->proof_depth,
                                       with->proof_depth)+1;
            ClauseSetTPTPType(paramod,
                              ClauseQueryTPTPType(with));
            ClauseSetProp(paramod,
                     ClauseGiveProps(parent_alias, CPIsSOS)|
                          ClauseGiveProps(with, CPIsSOS));
            if(parent_alias!=with)
            {
               ClauseSetTPTPType(paramod,
                                 TPTPTypesCombine(
                                    ClauseQueryTPTPType(paramod),
                                    ClauseQueryTPTPType(parent_alias)));
            }
            DocClauseCreationDefault(paramod, inf_type, parent_alias, with);
            ClausePushDerivation(paramod,
                                 inf_type==inf_sim_paramod?DCSimParamod:DCParamod,
                                 parent_alias, with);
            ClauseSetInsert(store, paramod);
         }
         test = ClausePosNextParamodPair(pos1, pos2, true, pm_type != ParamodPlain);
      }
   }
   ClausePosFree(pos1);
   ClausePosFree(pos2);

   return paramod_count;
}


/*-----------------------------------------------------------------------
//
// Function: ComputeAllParamodulants()
//
//   Compute all paramodulants between clause and with_set, put them
//   into store.
//
// Global Variables: -
//
// Side Effects    : By called functions, memory manangement.
//
/----------------------------------------------------------------------*/

long ComputeAllParamodulants(OCB_p ocb, Clause_p clause,
              Clause_p parent_alias, ClauseSet_p
              with_set, ClauseSet_p store, VarBank_p
              freshvars, ParamodulationType pm_type)
{
   Clause_p handle;
   long     paramod_count = 0;

   for(handle = with_set->anchor->succ; handle != with_set->anchor;
       handle = handle->succ)
   {
      paramod_count +=
    ComputeClauseClauseParamodulants(ocb, clause,
                                          parent_alias, handle,
                                          store, freshvars, pm_type);
   }
   return paramod_count;
}


/*-----------------------------------------------------------------------
//
// Function: ComputeIntoParamodulants()
//
//   Compute all paramodulants from clause into clauses in
//   into_index.
//
// Global Variables: -
//
// Side Effects    : Memory operations.
//
/----------------------------------------------------------------------*/


long ComputeIntoParamodulants(ParamodInfo_p pminfo,
                              ParamodulationType type,
                              Clause_p clause,
                              OverlapIndex_p into_index,
                              OverlapIndex_p negp_index,
                              ClauseSet_p store)
{
   long          res = 0;
   PStack_p      pos_stack = PStackAlloc();
   Term_p        olterm;
   CompactPos    pos;

   ClauseCollectFromTermsPos(clause, pos_stack);
   pminfo->from = clause;

   while(!PStackEmpty(pos_stack))
   {
      pos    = PStackPopInt(pos_stack);
      olterm = PStackPopP(pos_stack);
      pminfo->from_cpos  = pos;
      pminfo->from_pos   = UnpackClausePos(pos, clause);
      res += compute_pos_into_pm(pminfo, type, olterm, negp_index, store);
      if(EqnIsEquLit(pminfo->from_pos->literal))
      {
         res += compute_pos_into_pm(pminfo, type, olterm, into_index, store);
      }
      ClausePosFree(pminfo->from_pos);
   }
   PStackFree(pos_stack);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: ComputeFromParamodulants()
//
//   Compute all paramodulants from clauses in from_index into
//   clause. The into-positions are grouped by term, so that each
//   distinct term is looked up and unified only once, and
//   simultaneous paramodulants (which replace all occurrences of the
//   term) are generated only once.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

long ComputeFromParamodulants(ParamodInfo_p pminfo,
                              ParamodulationType type,
                              Clause_p clause,
                              OverlapIndex_p from_index,
                              ClauseSet_p store)
{
   long          res = 0;
   PStack_p      pos_stack = PStackAlloc();
   PStack_p      into_cpos = PStackAlloc();
   PStack_p      into_pos  = PStackAlloc();
   Term_p        olterm;
   CompactPos    pos;
   ClausePos_p   cpos;
   PStackPointer i, j;

   ClauseCollectIntoTermsPos(clause, pos_stack);
   pminfo->into = clause;

   /* pos_stack holds (term, position) pairs. Process them from the
      top, collecting all positions of each term the first time it
      is met. Processed entries are marked by a NULL term. */
   for(i = PStackGetSP(pos_stack)-2; i >= 0; i -= 2)
   {
      olterm = PStackElementP(pos_stack, i);
      if(!olterm)
      {
         continue;
      }
      for(j = i; j >= 0; j -= 2)
      {
         if(PStackElementP(pos_stack, j) != olterm)
         {
            continue;
         }
         PStackAssignP(pos_stack, j, NULL);
         pos  = PStackElementInt(pos_stack, j+1);
         cpos = UnpackClausePos(pos, clause);
         /* Positive/positive top level has already been done in the
            into-case.*/
         if(EqnIsNegative(cpos->literal) || !ClausePosIsTop(cpos))
         {
            PStackPushInt(into_cpos, pos);
            PStackPushP(into_pos, cpos);
         }
         else
         {
            ClausePosFree(cpos);
         }
      }
      if(!PStackEmpty(into_pos))
      {
         res += compute_pos_from_pm(pminfo, type, olterm,
                                    into_cpos, into_pos,
                                    from_index, store);
      }
      while(!PStackEmpty(into_pos))
      {
         ClausePosFree(PStackPopP(into_pos));
      }
      PStackReset(into_cpos);
   }
   PStackFree(into_pos);
   PStackFree(into_cpos);
   PStackFree(pos_stack);
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: ComputeAllParamodulantsIndexed()
//
//   Compute all paramodulants (of the right pm_type) between clause
//   and clauses in the indices. Put them into store. Return number of
//   clauses generated.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

long ComputeAllParamodulantsIndexed(OCB_p ocb,
                                    VarBank_p freshvars,
                                    Clause_p clause,
                                    Clause_p parent_alias,
                                    OverlapIndex_p into_index,
                                    OverlapIndex_p negp_index,
                                    OverlapIndex_p from_index,
                                    ClauseSet_p store,
                                    ParamodulationType pm_type)
{
   TB_p bank = ClauseGetBank(clause);
   long res = 0;
   ParamodInfoCell pminfo;

   pminfo.bank      = bank;
   pminfo.freshvars = freshvars;
   pminfo.ocb       = ocb;
   pminfo.new_orig  = parent_alias;

   res += ComputeIntoParamodulants(&pminfo,
                                   pm_type,
                                   clause,
                                   into_index,
                                   negp_index,
                                   store);

   res += ComputeFromParamodulants(&pminfo,
                                   pm_type,
                                   clause,
                                   from_index,
                                   store);

   return res;
}



/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
