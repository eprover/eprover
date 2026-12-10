/*-----------------------------------------------------------------------

  File  : ccl_clausefunc.c

  Author: Stephan Schulz

  Contents

  Clause functions that need to know about sets.

  Copyright 1998-2026 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Changes

  Created: New, partitioned ccl_clausesets.h

  -----------------------------------------------------------------------*/


#include "ccl_clausefunc.h"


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
// Function: archive_copy()
//
//   Create a copy of clause that takes over its info and
//   derivation. The clause gets a new derivation that quotes the copy
//   with the given code. Returns the copy, which is not yet in any
//   set.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

static Clause_p archive_copy(Clause_p clause, DerivationCode quote)
{
   Clause_p archclause = ClauseFlatCopy(clause);

   archclause->info = clause->info;
   archclause->derivation = clause->derivation;
   clause->info       = NULL;
   clause->derivation = NULL;
   ClausePushDerivation(clause, quote, archclause);

   return archclause;
}


/*-----------------------------------------------------------------------
//
// Function: step_wanted()
//
//   Return true if a full proof object asks for the clause to be
//   archived in step_archive before a further simplification step.
//   A clause whose derivation is only a reference to its parent needs
//   no copy, since that parent already is the premise of the step.
//
// Global Variables: PrintProofObject
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static bool step_wanted(ClauseSet_p step_archive, Clause_p clause)
{
   return step_archive && PrintProofObject >= POSingleStepDerivation
      && clause->derivation && !PStackEmpty(clause->derivation)
      && !ClauseIsDummyQuote(clause);
}


/*-----------------------------------------------------------------------
//
// Function: side_in_copy()
//
//   Return the place in copy, a flat copy of clause, that corresponds
//   to side, a side of a literal of clause.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static Term_p* side_in_copy(Clause_p copy, Clause_p clause, Term_p *side)
{
   Eqn_p lit = clause->literals, copy_lit = copy->literals;

   while(side != &(lit->lterm) && side != &(lit->rterm))
   {
      lit = lit->next;
      copy_lit = copy_lit->next;
   }
   return side == &(lit->lterm)?&(copy_lit->lterm):&(copy_lit->rterm);
}


/*-----------------------------------------------------------------------
//
// Function: unif_all_pairs()
//
//   Assuming that stack contains [s1, t1, s2, t2, ..., sn, tn]
//   computes simultaneous unifier of s1 =?= t1, ..., sn =?= tn
//   and stores it in subst.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool unif_all_pairs(PStack_p pairs, Subst_p subst)
{
   assert(PStackGetSP(pairs) % 2 == 0);
   PStackPointer pos = PStackGetSP(subst);
   bool unifies = true;

   while(unifies && !PStackEmpty(pairs))
   {
      Term_p s = PStackPopP(pairs);
      Term_p t = PStackPopP(pairs);

      unifies = SubstMguComplete(s, t, subst);
   }

   if (!unifies)
   {
      SubstBacktrackToPos(subst, pos);
   }
   return unifies;
}

/*-----------------------------------------------------------------------
//
// Function: collect_free_vars()
//
//   Returns free variables of term t, except in subterm t|idx_to_skip.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

OrdSet_p collect_free_vars(Term_p t, TB_p bank, int idx_to_skip)
{
   assert(idx_to_skip < t->arity);

   OrdSet_p res = NULL;
   TFormulaCollectFreeVars(bank, t, &res);
   if (TermIsFreeVar(t->args[idx_to_skip]))
   {
      bool removed = OrdSetDeleteEntry(&res, t->args[idx_to_skip]);
      UNUSED(removed); // stiffle the warning in non-debug version
      assert(removed);
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseCanonCompareRef()
//
///  Compare two indirectly pointed to clauses with
//   ClauseStructWeightLexCompare().
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

int ClauseCanonCompareRef(const void *clause1ref, const void* clause2ref)
{
   const Clause_p* c1 = clause1ref;
   const Clause_p* c2 = clause2ref;

   return CMP(ClauseStructWeightLexCompare(*c1, *c2),0);
}



/*---------------------------------------------------------------------*/
/*                         Exported Functions                          */
/*---------------------------------------------------------------------*/


/*-----------------------------------------------------------------------
//
// Function: ClauseRemoveLiteralRef()
//
//   Remove *lit from clause, adjusting counters as necessary.
//
// Global Variables: -
//
// Side Effects    : Changes clause and possibly clause->set->literals
//
/----------------------------------------------------------------------*/

void ClauseRemoveLiteralRef(Clause_p clause, Eqn_p *lit)
{
   Eqn_p handle = *lit;

   if(EqnIsPositive(handle))
   {
      clause->pos_lit_no--;
   }
   else
   {
      clause->neg_lit_no--;
   }
   if(clause->set)
   {
      clause->set->literals--;
   }
   clause->weight -= EqnStandardWeight(handle);
   EqnListDeleteElement(lit);
}


/*-----------------------------------------------------------------------
//
// Function: ClauseRemoveLiteral()
//
//   Remove lit from clause, adjusting counters as necessary. This is
//   a lot less efficient then ClauseRemoveLiteralRef(), as we have to
//   search for the literal.
//
// Global Variables: -
//
// Side Effects    : Changes clause and possibly clause->set->literals
//
/----------------------------------------------------------------------*/

void ClauseRemoveLiteral(Clause_p clause, Eqn_p lit)
{
   EqnRef handle = &(clause->literals);

   while(*handle!=lit)
   {
      assert(*handle);
      handle = &((*handle)->next);
   }
   ClauseRemoveLiteralRef(clause, handle);
}


/*-----------------------------------------------------------------------
//
// Function: ClauseFlipLiteralSign()
//
//   Change the sign of lit, adjusting counters as necessary.
//
// Global Variables: -
//
// Side Effects    : Changes clause.
//
/----------------------------------------------------------------------*/

void ClauseFlipLiteralSign(Clause_p clause, Eqn_p lit)
{
   if(EqnIsPositive(lit))
   {
      clause->pos_lit_no--;
      clause->neg_lit_no++;
   }
   else
   {
      clause->neg_lit_no--;
      clause->pos_lit_no++;
   }
   EqnFlipProp(lit, EPIsPositive);
}


/*-----------------------------------------------------------------------
//
// Function: ClauseRemoveSuperfluousLiterals()
//
//   Remove duplicate and trivial negative literals from the
//   clause. Return number of removed literals. A full proof object
//   keeps the clause before the step in step_archive.
//
// Global Variables: -
//
// Side Effects    : Changes clause, termbanks
//
/----------------------------------------------------------------------*/

int ClauseRemoveSuperfluousLiterals(Clause_p clause, ClauseSet_p step_archive)
{
   Eqn_p handle;
   int   removed = 0;
   Clause_p before = ClauseArchiveStepBegin(step_archive, clause);

   assert(!ClauseIsAnyPropSet(clause, CPIsDIndexed|CPIsSIndexed));

   removed += EqnListRemoveResolved(&(clause->literals));
   removed += EqnListRemoveDuplicates(clause->literals);

   if(removed)
   {
      clause->neg_lit_no = 0;
      clause->pos_lit_no = 0;
      handle = clause->literals;
      ClauseDelProp(clause, CPInitial|CPLimitedRW);

      while(handle)
      {
         if(EqnIsPositive(handle))
         {
            clause->pos_lit_no++;
         }
         else
         {
            clause->neg_lit_no++;
         }
         handle = handle->next;
      }

      if(clause->set)
      {
         clause->set->literals-=removed;
      }
   }
   ClauseArchiveStepEnd(step_archive, clause, before, removed);
   if(removed)
   {
      ClausePushDerivation(clause, DCNormalize);
   }
   return removed;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseSetRemoveSuperflousLiterals()
//
//   For all clauses in set remove the trivial and duplicated
//   literals. Return number of literals removed. A full proof object
//   keeps each clause before the step in step_archive.
//
// Global Variables: -
//
// Side Effects    : Only as described
//
/----------------------------------------------------------------------*/

long ClauseSetRemoveSuperfluousLiterals(ClauseSet_p set,
                                        ClauseSet_p step_archive)
{
   Clause_p handle;
   long res = 0;

   for(handle = set->anchor->succ; handle!=set->anchor; handle =
          handle->succ)
   {
      res += ClauseRemoveSuperfluousLiterals(handle, step_archive);
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseSetCanonize()
//
//   Canonize a clause set by canonizing all
//   clauses, and sorting them in the order defined by
//   ClauseStructWeightLexCompare(). A full proof object keeps each
//   clause before it loses literals in step_archive.
//
// Global Variables: -
//
// Side Effects    : Memory usage.
//
/----------------------------------------------------------------------*/

void ClauseSetCanonize(ClauseSet_p set, ClauseSet_p step_archive)
{
   Clause_p handle;

   for(handle = set->anchor->succ; handle!= set->anchor;
       handle = handle->succ)
   {
      ClauseRemoveSuperfluousLiterals(handle, step_archive);
      ClauseCanonize(handle);
   }
   ClauseSetSort(set, ClauseCanonCompareRef);

   /* printf("Canonized: \n");
      ClauseSetPrint(stdout, set, true); */
}

/*-----------------------------------------------------------------------
//
// Function: ClauseRemoveACResolved()
//
//   Remove AC-resolved literals. A full proof object keeps the clause
//   before the step in step_archive.
//
// Global Variables: -
//
// Side Effects    : As above
//
/----------------------------------------------------------------------*/

int ClauseRemoveACResolved(Clause_p clause, ClauseSet_p step_archive)
{
   int   removed = 0;
   Sig_p sig;
   Clause_p before;

   if(clause->neg_lit_no==0)
   {
      return 0;
   }
   sig = EqnGetBank(clause->literals)->sig;
   before = ClauseArchiveStepBegin(step_archive, clause);
   removed += EqnListRemoveACResolved(&(clause->literals));
   clause->neg_lit_no -= removed ;
   ClauseArchiveStepEnd(step_archive, clause, before, removed);
   if(removed)
   {
      ClauseDelProp(clause, CPInitial|CPLimitedRW);
      DocClauseModification(GlobalOut, OutputLevel, clause,
                            inf_ac_resolution, NULL, sig, NULL);
      ClausePushACResDerivation(clause, sig);
   }
   if(clause->set)
   {
      clause->set->literals-=removed;
   }
   return removed;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseUnitSimplifyTest()
//
//   Return true if clause can be simplified by a top-simplify-reflect
//   step with the (non-orientable) unit clause simplifier.
//
// Global Variables: -
//
// Side Effects    : Changes clause and values in set
//
/----------------------------------------------------------------------*/

bool ClauseUnitSimplifyTest(Clause_p clause, Clause_p simplifier)
{
   bool positive,tmp;
   EqnRef handle;
   Eqn_p  simpl;

   assert(ClauseIsUnit(simplifier));
   simpl = simplifier->literals;
   assert(EqnIsNegative(simpl)||!EqnIsOriented(simpl));

   positive = EqnIsPositive(simpl);

   if(EQUIV(positive, ClauseIsPositive(clause)))
   {
      return 0;
   }

   handle = &(clause->literals);

   while(*handle)
   {
      tmp = EqnIsPositive(*handle);
      if(XOR(positive,tmp)&&EqnSubsumeP(simpl,*handle))
      {
         return true;
      }
      handle = &((*handle)->next);
   }
   return false;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseArchive()
//
//   Move clause into the archive. Create a fresh copy pointing to the
//   old clause in its derivation and return it. Also set the
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

Clause_p ClauseArchive(ClauseSet_p archive, Clause_p clause)
{
   Clause_p newclause;

   assert(archive);
   assert(clause);

   newclause = ClauseFlatCopy(clause);
   ClausePushDerivation(newclause, DCCnfQuote, clause);

   ClauseSetInsert(archive, clause);

   return newclause;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseArchiveCopy()
//
//   Create an archive copy of clause in archive. The
//   archive copy inherits info and derivation. The original loses
//   info, and gets a new derivation that points to the archive
//   copy. Returns pointer to the archived copy.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

Clause_p ClauseArchiveCopy(ClauseSet_p archive, Clause_p clause)
{
   Clause_p archclause;

   assert(archive);
   assert(clause);

   archclause = archive_copy(clause, DCCnfQuote);
   ClauseSetInsert(archive, archclause);

   return archclause;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseArchiveStep()
//
//   Before a simplification step changes clause, keep the clause as
//   it is in step_archive if a full proof object asks for it, so that
//   the step has an explicit premise.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void ClauseArchiveStep(ClauseSet_p step_archive, Clause_p clause)
{
   if(step_wanted(step_archive, clause))
   {
      ClauseSetInsert(step_archive, archive_copy(clause, DCCnfStepQuote));
   }
}


/*-----------------------------------------------------------------------
//
// Function: ClauseArchiveStepBegin()
//
//   As ClauseArchiveStep(), for a simplification whose effect is
//   not yet known. Returns the copy, to be passed to
//   ClauseArchiveStepEnd(), or NULL if none is wanted.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

Clause_p ClauseArchiveStepBegin(ClauseSet_p step_archive, Clause_p clause)
{
   return step_wanted(step_archive, clause)?
      archive_copy(clause, DCCnfStepQuote):NULL;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseArchiveStepEnd()
//
//   Finish what ClauseArchiveStepBegin() started. If the clause
//   changed, the copy goes to step_archive. Otherwise the copy gives
//   back what it took over and is freed.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void ClauseArchiveStepEnd(ClauseSet_p step_archive, Clause_p clause,
                          Clause_p before, bool changed)
{
   if(!before)
   {
      return;
   }
   if(changed)
   {
      ClauseSetInsert(step_archive, before);
   }
   else
   {
      PStackFree(clause->derivation);
      clause->derivation = before->derivation;
      clause->info       = before->info;
      before->derivation = NULL;
      before->info       = NULL;
      ClauseFree(before);
   }
}


/*-----------------------------------------------------------------------
//
// Function: ClauseArchiveSteps()
//
//   Record the steps that took side, a side of a literal of clause,
//   to nf as inferences with code op, and set side to nf. steps
//   holds three entries per step, its demodulator, the subterm it
//   produced and the position of that subterm as a stack of argument
//   indices (NULL if no full proof object is built). These stacks are
//   freed here.
//
//   For a full proof object, the clause is archived in step_archive
//   before each step. New terms in the bank would change the search,
//   so a copy only gets the subterm of the step before it, recorded
//   in step_sides, and DerivationCompute() builds its term if the copy
//   is printed. The first copy is made even if clause only quotes its
//   parent, since the next copy builds on it.
//
// Global Variables: PrintProofObject
//
// Side Effects    : Changes clause, memory operations
//
/----------------------------------------------------------------------*/

void ClauseArchiveSteps(ClauseSet_p step_archive, PStack_p step_sides,
                        Clause_p clause, Term_p *side, Term_p nf,
                        PStack_p steps, DerivationCode op)
{
   bool stepwise = step_archive &&
      PrintProofObject >= POSingleStepDerivation;
   Term_p *copy_side, *prev_side = NULL;
   Clause_p copy;
   PStack_p path;
   PStackPointer i;

   for(i=0; i<PStackGetSP(steps); i+=3)
   {
      if(stepwise)
      {
         copy = archive_copy(clause, DCCnfStepQuote);
         ClauseSetInsert(step_archive, copy);
         copy_side = side_in_copy(copy, clause, side);
         if(prev_side)
         {
            *copy_side = PStackElementP(steps, i-2);
            path = PStackElementP(steps, i-1);
            PStackPushP(step_sides, copy);
            PStackPushP(step_sides, copy_side);
            PStackPushP(step_sides, prev_side);
            PStackPushInt(step_sides, PStackGetSP(path));
            PStackPushStack(step_sides, path);
         }
         prev_side = copy_side;
      }
      ClausePushDerivation(clause, op, PStackElementP(steps, i));
   }
   for(i=2; i<PStackGetSP(steps); i+=3)
   {
      path = PStackElementP(steps, i);
      if(path)
      {
         PStackFree(path);
      }
   }
   *side = nf;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseStepParent()
//
//   If the derivation of clause starts with a reference to a copy
//   that a full proof object archived before a simplification step,
//   return that copy, else NULL. Such a reference has its own code,
//   DCCnfStepQuote. The search follows these copies to see the
//   derivation clause would have without them.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

Clause_p ClauseStepParent(Clause_p clause)
{
   if(!clause->derivation || PStackGetSP(clause->derivation) < 2 ||
      PStackElementInt(clause->derivation, 0) != DCCnfStepQuote)
   {
      return NULL;
   }
   return PStackElementP(clause->derivation, 1);
}


/*-----------------------------------------------------------------------
//
// Function: ClauseSetArchiveCopy()
//
//   Create an archive copy of each clause in set in archive. The
//   archive copy inherits info and derivation. The original loses
//   info, and gets a new derivation that points to the archive copy.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void ClauseSetArchiveCopy(ClauseSet_p archive, ClauseSet_p set)
{
   Clause_p handle;

   assert(archive);
   assert(set);

   for(handle = set->anchor->succ; handle!= set->anchor;
       handle = handle->succ)
   {
      ClauseArchiveCopy(archive, handle);
   }
}


/*-----------------------------------------------------------------------
//
// Function:ClauseIsOrphaned()
//
//   Return true if the clause is orphaned, i.e. if one of the direct
//   premises of the original generating inferences that generated it
//   has been back-simplified. Copies archived for a full proof object
//   are looked through, see ClauseStepParent().
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool ClauseIsOrphaned(Clause_p clause)
{
   PStackPointer i = 1;
   int n;
   DerivationCode op;
   Clause_p parent;

   assert(clause);

   while((parent = ClauseStepParent(clause)))
   {
      clause = parent;
   }

   if(!clause->derivation)
   {
      return false;
   }
   if(PStackEmpty(clause->derivation))
   {
      return false;
   }

   op = PStackElementInt(clause->derivation, 0);

   if(!DCOpIsGenerating(op))
   {
      return false;
   }
   for(n=1; n<=DC_MAX_ARGS && DCOpHasArg(op,n); n++, i++)
   {
      if(DCOpHasCnfArg(op,n))
      {
         parent = PStackElementP(clause->derivation, i);
         if(ClauseQueryProp(parent,CPIsDead))
         {
            return true;
         }
      }
   }
   while(i<PStackGetSP(clause->derivation) &&
         ((op = PStackElementInt(clause->derivation, i))==DCCnfAddArg))
   {
      i++;
      parent = PStackElementP(clause->derivation, i);
      if(ClauseQueryProp(parent,CPIsDead))
      {
         return true;
      }
      i++;
   }
   return false;
}


/*-----------------------------------------------------------------------
//
// Function: ClauseSetDeleteOrphans()
//
//   Remove all orphaned clauses, returning the number of clauses
//   eliminated.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

long ClauseSetDeleteOrphans(ClauseSet_p set)
{
   Clause_p handle;

   assert(set);
   assert(!set->demod_index);

   handle = set->anchor->succ;
   while(handle != set->anchor)
   {
      if(ClauseIsOrphaned(handle))
      {
         ClauseSetProp(handle,CPDeleteClause);
      }
      else
      {
         ClauseDelProp(handle,CPDeleteClause);
      }
      handle = handle->succ;
   }
   return ClauseSetDeleteMarkedEntries(set);
}





/*-----------------------------------------------------------------------
//
// Function: PStackClausePrint()
//
//   Print the clauses on the stack.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

void PStackClausePrint(FILE* out, PStack_p stack, char* extra)
{
   PStackPointer i;
   Clause_p clause;

   for(i=0; i<PStackGetSP(stack); i++)
   {
      clause = PStackElementP(stack, i);
      ClausePrint(out, clause, true);
      if(extra)
      {
         fprintf(out, "%s", extra);
      }
      fputc('\n', out);
   }
}

/*-----------------------------------------------------------------------
//
// Function: ClauseEliminateNakedBooleanVariables()
//
//   If the clause containts boolean variables X and ~X, convert the
//   clause to {$true}. If the clause C contains only X replace the
//   clause with C[X |-> $false]. If the clause C contains only ~X replace
//   C with C[X |-> $true]. Returns true if a clause becomes a tautology.
//   A full proof object keeps the clause before the step in
//   step_archive.
//
// Global Variables: -
//
// Side Effects    : literals field may be changed
//
/----------------------------------------------------------------------*/

bool ClauseEliminateNakedBooleanVariables(Clause_p clause,
                                          ClauseSet_p step_archive)
{
   if(ClauseIsEmpty(clause))
   {
      return false;
   }

   PStack_p all_lits       = ClauseToStack(clause);
   Clause_p before         = ClauseArchiveStepBegin(step_archive, clause);
   Eqn_p    lit            = NULL;
   Term_p   var            = NULL;
   bool     eliminated_var = false;
   Eqn_p    res            = NULL;
   Subst_p  subst          = SubstAlloc();
   const TB_p   bank       = EqnGetBank(clause->literals);
   const Term_p true_term  = bank->true_term;
   const Term_p false_term = bank->false_term;

   while(!PStackEmpty(all_lits))
   {
      lit = PStackPopP(all_lits);

      if(EqnIsBoolVar(lit))
      {
         assert(TermIsFreeVar(lit->lterm));
         var = lit->lterm;

         if(EqnIsPositive(lit))
         {
            if(var->binding && var->binding == true_term)
            {
               // there was a negative equation previously that bound
               // this variable -- which means we have X and ~X.
               EqnListFree(clause->literals);
               clause->literals = EqnCreateTrueLit(bank);
               assert(eliminated_var);
               break;
            }
            else
            {
               if(!var->binding)
               {
                  SubstAddBinding(subst, var, false_term);
               }
               EqnDelProp(lit, EPIsPositive);
               lit->lterm = true_term; // now lit becomes false and will be deleted
               eliminated_var = true;
            }
         }
         else
         {
            if(var->binding && var->binding == false_term)
            {
               // analogous to the previous case
               EqnListFree(clause->literals);
               clause->literals = EqnCreateTrueLit(bank);
               assert(eliminated_var);
               break;
            }
            else
            {
               if(!var->binding)
               {
                  SubstAddBinding(subst, var, true_term);
               }
               lit->lterm = true_term;
               eliminated_var = true;
            }
         }
      }
   }

   ClauseArchiveStepEnd(step_archive, clause, before, eliminated_var);
   if(eliminated_var)
   {
      res = EqnListCopyOpt(clause->literals);
      EqnListFree(clause->literals);
      clause->literals = res;
      ClauseRemoveSuperfluousLiterals(clause, step_archive);
      ClauseRecomputeLitCounts(clause);
      ClausePushDerivation(clause, DCNormalize);
   }

   PStackFree(all_lits);
   SubstDelete(subst);
   return EqnListFindTrue(clause->literals);
}


/*-----------------------------------------------------------------------
//
// Function: ClauseRecognizeInjectivity()
//
//   Create a clause that postulates existence of an inverse function
//   for a given expression. In other words:
//
//           f X_1 ... X_n != f Y1 ... Y_n \/ X_i = Y_i
//     -------------------------------------------------------
//        inv_f_i(f sigma(X_1) ... X_i ... sigma(X_n)) = X_i
//
//   where for some subset I of indexes from 1 to n, X_i = Y_i
//   for each i in I, and for complementary set of indexes J
//   there all X_j and Y_j (j \in J) and different from all X_i
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

Clause_p ClauseRecognizeInjectivity(TB_p terms, Clause_p clause)
{
   assert(clause);
   Clause_p res = NULL;

   if(clause->pos_lit_no == 1 && clause->neg_lit_no == 1)
   {
      Eqn_p pos_lit = EqnIsPositive(clause->literals) ?
                        clause->literals : clause->literals->next;
      Eqn_p neg_lit = EqnIsNegative(clause->literals) ?
                        clause->literals : clause->literals->next;
      assert(EqnIsPositive(pos_lit));
      assert(EqnIsNegative(neg_lit));

      if (EqnIsEquLit(pos_lit) && EqnIsEquLit(neg_lit) &&
          TermIsFreeVar(pos_lit->lterm) && TermIsFreeVar(pos_lit->rterm) &&
          pos_lit->lterm != pos_lit->rterm &&
          !TermIsTopLevelAnyVar(neg_lit->lterm) && !TermIsTopLevelAnyVar(neg_lit->rterm)
          && neg_lit->lterm->f_code == neg_lit->rterm->f_code
          && neg_lit->lterm->f_code > terms->sig->internal_symbols
          && !TypeIsArrow(neg_lit->lterm->type)
          && !SigQueryFuncProp(EqnGetBank(neg_lit)->sig, neg_lit->lterm->f_code, FPIsInjDefSkolem)
          && TermStandardWeight(neg_lit->lterm) == TermStandardWeight(neg_lit->rterm)
          && TermStandardWeight(neg_lit->lterm)
               == (DEFAULT_FWEIGHT + neg_lit->lterm->arity*DEFAULT_VWEIGHT)
          && neg_lit->lterm->arity > 0)
      {
         assert(neg_lit->lterm->arity == neg_lit->rterm->arity);

         int idx_var_occ = -1; // index where X or Y appears in f s1 ... X ... sn
         for (int i=0; idx_var_occ == -1 && i<neg_lit->lterm->arity; i++)
         {
            if (neg_lit->lterm->args[i] == pos_lit->lterm &&
                neg_lit->rterm->args[i] == pos_lit->rterm)
            {
               idx_var_occ = i;
            }
            else if (neg_lit->lterm->args[i] == pos_lit->rterm &&
                     neg_lit->rterm->args[i] == pos_lit->lterm)
            {
               idx_var_occ = i;
            }
         }

         if (idx_var_occ != -1)
         {
            bool rule_applicable = true;

            // TPCheckFlag means that the variable appears as X_i = X_i
            // TPOpFlag means that the varaible appears as X_i = Y_i
            TermDelProp(neg_lit->lterm, DEREF_NEVER, TPOpFlag|TPCheckFlag);
            TermDelProp(neg_lit->rterm, DEREF_NEVER, TPOpFlag|TPCheckFlag);

            PStack_p skolem_vars = PStackAlloc();

            for(int i=0; rule_applicable && i<neg_lit->lterm->arity; i++)
            {
               Term_p lvar = neg_lit->lterm->args[i], rvar = neg_lit->rterm->args[i];

               assert(TermIsFreeVar(lvar));
               assert(TermIsFreeVar(rvar));

               if (lvar == rvar)
               {
                  if (TermCellQueryProp(lvar, TPCheckFlag) ||
                      TermCellQueryProp(rvar, TPCheckFlag))
                  {
                     /* Variable can appear again only if it is equal to its rhs-pair */
                     rule_applicable = false;
                  }
                  else if (!TermCellQueryProp(lvar, TPOpFlag))
                  {
                     /* We are seeing the variable for the first time */
                     TermCellSetProp(lvar, TPOpFlag);
                     PStackPushP(skolem_vars, lvar);
                  }
               }
               else
               {
                  if (TermCellIsAnyPropSet(lvar, TPCheckFlag|TPOpFlag) ||
                      TermCellIsAnyPropSet(rvar, TPCheckFlag|TPOpFlag))
                  {
                     /* Variable that is different from tis rhs-pair cannot appear again  */
                     rule_applicable = false;
                  }
                  else
                  {
                     TermCellSetProp(lvar, TPCheckFlag);
                     TermCellSetProp(rvar, TPCheckFlag);
                  }
               }
            }

            // reset term properties again
            TermDelProp(neg_lit->lterm, DEREF_NEVER, TPOpFlag|TPCheckFlag);
            TermDelProp(neg_lit->rterm, DEREF_NEVER, TPOpFlag|TPCheckFlag);

            if (rule_applicable)
            {
               // substitution did not bind X or Y
               assert(!pos_lit->lterm->binding);
               assert(!pos_lit->rterm->binding);

               Term_p inverse_arg = neg_lit->lterm;
               Term_p inverse_var = neg_lit->lterm->args[idx_var_occ];

               int vars_num = PStackGetSP(skolem_vars);

               Term_p inv_skolem_term; // let the compiler check if it is initialized

               if (vars_num)
               {
                  Type_p* arg_tys = TypeArgArrayAlloc(vars_num+1);
                  Term_p* args = TermArgTmpArrayAlloc(vars_num+1);

                  for(int i=0; i<vars_num; i++)
                  {
                     args[i] = PStackElementP(skolem_vars, i);
                     arg_tys[i] = args[i]->type;
                  }
                  args[vars_num] = inverse_arg;
                  arg_tys[vars_num] = inverse_arg->type;

                  FunCode new_inv_skolem_sym =
                     SigGetNewTypedSkolem(terms->sig, arg_tys, vars_num+1, pos_lit->lterm->type);
                  SigSetFuncProp(terms->sig, new_inv_skolem_sym, FPIsInjDefSkolem);

                  inv_skolem_term = TermTopAlloc(new_inv_skolem_sym, vars_num+1);
                  for(int i=0; i<vars_num+1; i++)
                  {
                     inv_skolem_term->args[i] = args[i];
                  }
                  inv_skolem_term->type = pos_lit->lterm->type;
                  inv_skolem_term = TBTermTopInsert(terms, inv_skolem_term);

                  TypeArgArrayFree(arg_tys, vars_num+1);
                  TermArgTmpArrayFree(args, vars_num+1);
               }
               else
               {
                  Type_p args[1] = {neg_lit->lterm->type};
                  FunCode new_inv_skolem_sym =
                     SigGetNewTypedSkolem(terms->sig, args, 1, pos_lit->lterm->type);
                  SigSetFuncProp(terms->sig, new_inv_skolem_sym, FPIsInjDefSkolem);
                  inv_skolem_term = TermTopAlloc(new_inv_skolem_sym, 1);
                  inv_skolem_term->args[0] = inverse_arg;
                  inv_skolem_term->type = pos_lit->lterm->type;
                  inv_skolem_term = TBTermTopInsert(terms, inv_skolem_term);
               }


               Eqn_p eqn = EqnAlloc(inv_skolem_term, inverse_var, terms, true);
               res = ClauseAlloc(eqn);
               res->proof_depth = clause->proof_depth+1;
               res->proof_size  = ProofSizeInf(clause->proof_size, 0);
               ClauseSetTPTPType(res, ClauseQueryTPTPType(clause));
               ClauseSetProp(res, ClauseGiveProps(clause, CPIsSOS));
               ClauseSetProp(res, CPIsPureInjectivity);
               // TODO: Clause documentation is not implemented at the moment.
               // DocClauseCreationDefault(clause, inf_efactor, clause, NULL);
               ClausePushDerivation(res, DCInvRec, clause);
            }

            PStackFree(skolem_vars);
         }
      }
   }

   return res;
}

/*-----------------------------------------------------------------------
//
// Function: ClauseSetInjectivityIsDefined()
//
//   Finds definitions of skolem symbols standing for the renaming of
//   the injectivity axiom.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

bool ClauseSetInjectivityIsDefined(ClauseSet_p all_defs, Clause_p inj_def)
{
   assert(inj_def->pos_lit_no == 1 && inj_def->neg_lit_no == 0);
   assert(all_defs);

   bool res = false;

   TB_p bank = EqnGetBank(inj_def->literals);
   Term_p lhs = TBInsertDisjoint(bank, inj_def->literals->lterm);
   Term_p rhs = TBInsertDisjoint(bank, inj_def->literals->rterm);

   Clause_p iter = all_defs->anchor->succ;
   while(!res && iter != all_defs->anchor)
   {
      assert(iter);
      assert(iter->pos_lit_no == 1 && iter->neg_lit_no == 0);

      Term_p cand_lhs = iter->literals->lterm, cand_rhs = iter->literals->rterm;
      if (cand_lhs->arity == lhs->arity)
      {
         PStack_p unif_stack = PStackAlloc();
         Subst_p subst = SubstAlloc();

         PStackPushP(unif_stack, rhs);
         PStackPushP(unif_stack, cand_rhs);

         for(int i=0; i<cand_lhs->arity; i++)
         {
            PStackPushP(unif_stack, lhs->args[i]);
            PStackPushP(unif_stack, cand_lhs->args[i]);
         }

         if (unif_all_pairs(unif_stack, subst) && SubstIsRenaming(subst))
         {
            res = true;
         }

         PStackFree(unif_stack);
         SubstDelete(subst);
      }

      iter = iter->succ;
   }


   return res;
}

/*-----------------------------------------------------------------------
//
// Function: ReplaceInjectivityDefs()
//
//   Replaces defintions of injectivity by clauses that
//   define inverse operators.
//
// Global Variables: -
//
// Side Effects    : Changes set and term bank.
//
/----------------------------------------------------------------------*/

long ClauseSetReplaceInjectivityDefs(ClauseSet_p set, ClauseSet_p archive, TB_p terms)
{
   Clause_p handle, next;
   ClauseSet_p tmp  = ClauseSetAlloc();
   long count = 0;

   assert(set);
   assert(!set->demod_index);

   handle = set->anchor->succ;
   while(handle != set->anchor)
   {
      assert(handle);
      next = handle->succ;

      Clause_p repl = ClauseRecognizeInjectivity(terms, handle);

      if(repl)
      {
         if (ClauseQueryProp(repl, CPIsPureInjectivity) &&
            !ClauseSetInjectivityIsDefined(tmp, repl))
         {
            ClauseSetMoveClause(archive, handle);
            ClauseSetInsert(tmp, repl);
            count++;
         }
         else
         {
            ClauseFree(repl);
         }
      }
      handle = next;
   }

   ClauseSetInsertSet(set, tmp);
   assert(ClauseSetEmpty(tmp));
   ClauseSetFree(tmp);

   return count;
}

/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
