/*-----------------------------------------------------------------------

  File  : che_gdweight.c

  Author: Stephan Schulz

  Contents

  Evaluation of a clause by E's version of TWEE-inspired goal-direced
  weight. Conjecture ground terms get a lower (better) weight here.

  Copyright 2026 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Created: Fri Jun  5 22:51:52 MET DST 1998

  -----------------------------------------------------------------------*/

#include "che_gdweight.h"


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
// Function: gd_term_weight()
//
//   Compute the weight of a term, counting variables as vweight and
//   function symbols as fweight. Conjecture ground terms are treated
//   special.
//
// Global Variables: -
//
// Side Effects    : Memory operations for the stack used.
//
/----------------------------------------------------------------------*/

long gd_term_weight(Term_p term, long vweight, long fweight,
                    double goal_multiplier, long goal_const)
{
   long res = 0;

   if(TermIsGround(term)&&TermCellQueryProp(term, TPIsConjectureTerm))
   {
      if(goal_multiplier == 0)
      {
         res = goal_const;
      }
      else
      {
         res = goal_const+goal_multiplier*(TermWeight(term, vweight, fweight));
      }
   }
   else
   {
      if(TermIsFreeVar(term) ||
         (TermIsAppliedFreeVar(term) && NormalizePatternAppVar(term)))
      {
         // if variable is of the form X xn where xn are bound variables -->
         // then it is counted as a simple variable
         res += vweight;
      }
      else
      {
         // lambdas (and corresponding bound var) are ignored.
         res += fweight*((TermIsPhonyApp(term) || TermIsDBLambda(term)) ? 0 : 1);
         for(int i=(TermIsDBLambda(term)?1:0); i<term->arity; i++)
         {
            res += gd_term_weight(term->args[i], vweight, fweight,
                                  goal_multiplier, goal_const);
         }
      }
   }
   return res;
}



/*-----------------------------------------------------------------------
//
// Function: gd_literal_weight()
//
//   Return weight of a literal. Atoms are weight without equational
//   encoding. pos_multiplier is applied to positive literals.
//   Applied variable's weights are multiplied by app_var_mult.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

double  gd_literal_weight(Eqn_p eq, double pos_multiplier, long vweight,
                          long fweight, double goal_multiplier,
                          long goal_const, double app_var_mult)
{
   double res = 0, lweight;
   long tmp;

   if(EqnIsEquLit(eq))
   {
      res = (double)gd_term_weight(eq->rterm, vweight, fweight,
                                   goal_multiplier, goal_const);
      //printf("Rterm: %f\n", res);
      res = TERM_APPLY_APP_VAR_MULT(res, eq->rterm, app_var_mult);
      res += fweight; /* Count the equal-predicate */
   }
   tmp = gd_term_weight(eq->lterm, vweight, fweight,
                        goal_multiplier, goal_const);
   lweight = (double)tmp;
   lweight = TERM_APPLY_APP_VAR_MULT(lweight, eq->lterm, app_var_mult);
   //printf("Lterm: %f = %ld\n", lweight, tmp);

   res += lweight;

   if(EqnIsPositive(eq))
   {
      res = res*pos_multiplier;
   }
   return res;
}



/*-----------------------------------------------------------------------
//
// Function: gd_clause_weight()
//
//   Compute the weight of a clause by counting function symbols and
//   variables and applying various modifiers.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

double gd_clause_weight(Clause_p clause, double
                        pos_multiplier, long vweight, long fweight,
                        double goal_multiplier, long goal_const,
                        double app_var_mult)
{
   Eqn_p  handle;
   double res = 0;

   //ClauseTSTPPrint(stdout, clause, true, true);
   //printf("\n");
   for(handle = clause->literals; handle; handle = handle->next)
   {
      res += gd_literal_weight(handle, pos_multiplier,
                               vweight, fweight,
                               goal_multiplier, goal_const,
                               app_var_mult);

   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: initialize_goal_terms()
//
//   Set TPIsConjectureTerm in all terms occuring in elements from
//   axioms with type negated_conjecture.
//
// Global Variables: -
//
// Side Effects    : Changes properties of shared terms.
//
/----------------------------------------------------------------------*/

void initialize_goal_terms(ClauseSet_p axioms)
{
   Clause_p handle;

   for(handle=axioms->anchor->succ;
       handle!=axioms->anchor;
       handle = handle->succ)
   {
      if(ClauseQueryTPTPType(handle)==CPTypeNegConjecture)
      {
         ClauseTermSetProp(handle, TPIsConjectureTerm);
      }
   }
}


/*-----------------------------------------------------------------------
//
// Function: crgd_init()
//
//   Mark the goal terms and compute the symbol weights: conjecture
//   symbols get conj_multiplier times the weight of their kind
//   (predicate, function symbol, constant), all others the weight
//   of their kind. This is the weight vector of
//   ConjectureRelativeSymbolWeight, but without rounding.
//
// Global Variables: -
//
// Side Effects    : Memory operations, changes properties of shared
//                   terms.
//
/----------------------------------------------------------------------*/

static void crgd_init(CRGDWeightParam_p data)
{
   FunCode  i;
   Clause_p handle;
   Sig_p    sig = data->ocb->sig;
   long     *occurrences;
   double   base;

   initialize_goal_terms(data->axioms);

   data->flimit   = sig->f_count+1;
   data->fweights = SizeMalloc(data->flimit*sizeof(double));
   occurrences    = SizeMalloc(data->flimit*sizeof(long));
   for(i=0; i<data->flimit; i++)
   {
      occurrences[i] = 0;
   }
   for(handle=data->axioms->anchor->succ;
       handle!=data->axioms->anchor;
       handle = handle->succ)
   {
      if(ClauseQueryTPTPType(handle)==CPTypeNegConjecture)
      {
         ClauseAddSymbolDistribution(handle, occurrences);
      }
   }
   data->fweights[0] = 0;
   for(i=1; i<data->flimit; i++)
   {
      base = SigIsPredicate(sig, i)?data->pweight:
         (SigFindArity(sig, i)?data->fweight:data->cweight);
      data->fweights[i] = occurrences[i]?data->conj_multiplier*base:base;
   }
   SizeFree(occurrences, data->flimit*sizeof(long));
   data->initialized = true;
}


/*-----------------------------------------------------------------------
//
// Function: crgd_fsum_weight()
//
//   Return the sum of the symbol and variable weights of term, as
//   TermFsumWeight() (without type frequencies), but with double
//   weights. Symbols newer than the weight vector and de Bruijn
//   variables get fweight. Applications of free variables (phony
//   applications) are not counted.
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static double crgd_fsum_weight(Term_p term, CRGDWeightParam_p data)
{
   double res = 0;

   if(TermIsFreeVar(term))
   {
      return data->vweight;
   }
   if(!TermIsPhonyApp(term))
   {
      if(term->f_code < data->flimit && !TermIsDBVar(term))
      {
         res += data->fweights[term->f_code];
      }
      else
      {
         res += data->fweight;
      }
   }
   for(int i = 0; i < term->arity; i++)
   {
      res += crgd_fsum_weight(term->args[i], data);
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: crgd_term_weight()
//
//   As crgd_fsum_weight(), but a ground subterm that occurs in the
//   negated conjecture (as marked by initialize_goal_terms()) weighs
//   goal_const + goal_multiplier * its crgd_fsum_weight().
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static double crgd_term_weight(Term_p term, CRGDWeightParam_p data)
{
   double res = 0;

   if(TermIsFreeVar(term))
   {
      return data->vweight;
   }
   if(TermIsGround(term) && TermCellQueryProp(term, TPIsConjectureTerm))
   {
      if(data->goal_multiplier == 0)
      {
         return data->goal_const;
      }
      return data->goal_const+
         data->goal_multiplier*crgd_fsum_weight(term, data);
   }
   if(!TermIsPhonyApp(term))
   {
      if(term->f_code < data->flimit && !TermIsDBVar(term))
      {
         res += data->fweights[term->f_code];
      }
      else
      {
         res += data->fweight;
      }
   }
   for(int i = 0; i < term->arity; i++)
   {
      res += crgd_term_weight(term->args[i], data);
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: crgd_literal_weight()
//
//   Return the weight of a literal. Without corrected_eq, this is
//   computed as EqnFunWeight() does: "=" is not counted, and the
//   $true of a non-equational literal is counted with its symbol
//   weight (never as a goal term). With corrected_eq, this is
//   computed as EqnCorrectedWeight() does: "=" is counted as
//   fweight, $true is not counted. Then max_literal_multiplier and
//   pos_multiplier are applied as in LiteralFunWeight().
//
// Global Variables: -
//
// Side Effects    : -
//
/----------------------------------------------------------------------*/

static double crgd_literal_weight(Eqn_p eq, CRGDWeightParam_p data)
{
   double res;

   if(data->corrected_eq)
   {
      if(EqnIsEquLit(eq))
      {
         res = crgd_term_weight(eq->rterm, data);
         if(!EqnIsOriented(eq))
         {
            res *= data->max_term_multiplier;
         }
         res += data->fweight; /* The equal-predicate */
         res = TERM_APPLY_APP_VAR_MULT(res, eq->rterm, data->app_var_mult);
      }
      else
      {
         res = 0;
      }
   }
   else
   {
      res = EqnIsEquLit(eq)?
         crgd_term_weight(eq->rterm, data):
         crgd_fsum_weight(eq->rterm, data);
      res = TERM_APPLY_APP_VAR_MULT(res, eq->rterm, data->app_var_mult);
      if(!EqnIsOriented(eq))
      {
         res *= data->max_term_multiplier;
      }
   }
   res += TERM_APPLY_APP_VAR_MULT(
      crgd_term_weight(eq->lterm, data)*data->max_term_multiplier,
      eq->lterm, data->app_var_mult);

   if(EqnIsMaximal(eq))
   {
      res = res*data->max_literal_multiplier;
   }
   if(EqnIsPositive(eq))
   {
      res = res*data->pos_multiplier;
   }
   return res;
}



/*---------------------------------------------------------------------*/
/*                         Exported Functions                          */
/*---------------------------------------------------------------------*/


/*-----------------------------------------------------------------------
//
// Function: GDClauseWeightInit()
//
//   Return an initialized WFCB for GDClauseWeight evaluation.
//
//   The new parameters are goal_multiplier and goal_const. Goal terms
//   are evaluated as (tw*goal_multiplier)+goal_const. To mimmic TWEE,
//   goal_multiplier should be 0.0 and goal_const should be fweight
//   (i.e. goal terms have the same weight as a normal constant).
//   To model normal clauseweight, set goal_multiplier to 1.0 and
//   goal_const to 0. Interesting things may happen with other
//   settings (or not).
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

WFCB_p GDClauseWeightInit(ClausePrioFun prio_fun, ClauseSet_p axioms,
                          int fweight, int
                          vweight, double pos_multiplier,
                          double goal_multiplier, long goal_const,
                          double app_var_mult)
{
   GDWeightParam_p data = GDWeightParamCellAlloc();

   data->fweight                = fweight;
   data->vweight                = vweight;
   data->pos_multiplier         = pos_multiplier;
   data->goal_multiplier        = goal_multiplier;
   data->goal_const             = goal_const;
   data->app_var_mult           = app_var_mult;
   data->goal_terms_initialized = false;
   data->axioms                 = axioms;

   return WFCBAlloc(GDClauseWeightCompute, prio_fun,
                    GDClauseWeightExit, data);
}


/*-----------------------------------------------------------------------
//
// Function: GDClauseWeightParse()
//
//   Parse a clauseweight-definition.
//
// Global Variables: -
//
// Side Effects    : Memory operations, Input
//
/----------------------------------------------------------------------*/

WFCB_p GDClauseWeightParse(Scanner_p in, OCB_p ocb, ProofState_p state)
{
   ClausePrioFun prio_fun;
   int fweight, vweight, goal_const;
   double pos_multiplier, goal_multiplier;
   double app_var_mult = APP_VAR_MULT_DEFAULT;

   AcceptInpTok(in, OpenBracket);
   prio_fun = ParsePrioFun(in);
   AcceptInpTok(in, Comma);
   fweight = ParseInt(in);
   AcceptInpTok(in, Comma);
   vweight = ParseInt(in);
   AcceptInpTok(in, Comma);
   pos_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   goal_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   goal_const = ParseInt(in);

   PARSE_OPTIONAL_AV_PENALTY(in, app_var_mult);

   AcceptInpTok(in, CloseBracket);

   return GDClauseWeightInit(prio_fun, state->axioms, fweight, vweight,
                             pos_multiplier, goal_multiplier,
                             goal_const, app_var_mult);
}


/*-----------------------------------------------------------------------
//
// Function: GDClauseWeightCompute()
//
//   Compute an evaluation for a clause.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

double GDClauseWeightCompute(void* data, Clause_p clause)
{
   GDWeightParam_p local = data;
   if(!local->goal_terms_initialized)
   {
      initialize_goal_terms(local->axioms);
      local->goal_terms_initialized = true;
   }

   return gd_clause_weight(clause,
                           local->pos_multiplier,
                           local->vweight,
                           local->fweight,
                           local->goal_multiplier,
                           local->goal_const,
                           local->app_var_mult);
}


/*-----------------------------------------------------------------------
//
// Function: GDClauseWeightExit()
//
//   Free the data entry in a clauseweight WFCB.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void GDClauseWeightExit(void* data)
{
   GDWeightParamCellFree(data);
}


/*-----------------------------------------------------------------------
//
// Function: CRGDWeightInit()
//
//   Return an initialized WFCB for ConjectureRelativeGDWeight. This
//   is ConjectureRelativeSymbolWeight with the goal term rule of
//   GDWeight: ground subterms of the negated conjecture weigh
//   goal_const + goal_multiplier * w, where w is their normal
//   weight. Special cases (for first-order problems):
//
//   - goal_multiplier 1, goal_const 0, corrected_eq false:
//     ConjectureRelativeSymbolWeight (if conj_multiplier times the
//     symbol weights are integers, as those are rounded there).
//   - conj_multiplier 1, fweight = cweight = pweight, goal_multiplier
//     1, goal_const 0, corrected_eq true: Refinedweight (and
//     Clauseweight with both max multipliers 1).
//   - conj_multiplier 1, fweight = cweight = pweight, both max
//     multipliers 1, corrected_eq true: GDWeight.
//
//   All four special cases give exactly the same search and output
//   as the original functions. The symbol weights are computed at
//   the first evaluation.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

WFCB_p CRGDWeightInit(ClausePrioFun prio_fun, OCB_p ocb,
                      ClauseSet_p axioms,
                      double conj_multiplier,
                      double fweight, double cweight,
                      double pweight, double vweight,
                      double max_term_multiplier,
                      double max_literal_multiplier,
                      double pos_multiplier,
                      double goal_multiplier, double goal_const,
                      bool corrected_eq, double app_var_mult)
{
   CRGDWeightParam_p data = CRGDWeightParamCellAlloc();

   data->ocb                    = ocb;
   data->axioms                 = axioms;
   data->conj_multiplier        = conj_multiplier;
   data->fweight                = fweight;
   data->cweight                = cweight;
   data->pweight                = pweight;
   data->vweight                = vweight;
   data->max_term_multiplier    = max_term_multiplier;
   data->max_literal_multiplier = max_literal_multiplier;
   data->pos_multiplier         = pos_multiplier;
   data->goal_multiplier        = goal_multiplier;
   data->goal_const             = goal_const;
   data->corrected_eq           = corrected_eq;
   data->app_var_mult           = app_var_mult;
   data->initialized            = false;
   data->flimit                 = 0;
   data->fweights               = NULL;

   return WFCBAlloc(CRGDWeightCompute, prio_fun,
                    CRGDWeightExit, data);
}


/*-----------------------------------------------------------------------
//
// Function: CRGDWeightParse()
//
//   Parse a ConjectureRelativeGDWeight definition:
//   (prio, conj_mult, fweight, cweight, pweight, vweight, max_term,
//    max_lit, pos_mult, goal_mult, goal_const, corrected_eq
//    [, app_var_mult])
//
// Global Variables: -
//
// Side Effects    : Memory operations, Input
//
/----------------------------------------------------------------------*/

WFCB_p CRGDWeightParse(Scanner_p in, OCB_p ocb, ProofState_p state)
{
   ClausePrioFun prio_fun;
   double conj_multiplier, fweight, cweight, pweight, vweight,
      max_term_multiplier, max_literal_multiplier, pos_multiplier,
      goal_multiplier, goal_const,
      app_var_mult = APP_VAR_MULT_DEFAULT;
   bool corrected_eq;

   AcceptInpTok(in, OpenBracket);
   prio_fun = ParsePrioFun(in);
   AcceptInpTok(in, Comma);
   conj_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   fweight = ParseFloat(in);
   AcceptInpTok(in, Comma);
   cweight = ParseFloat(in);
   AcceptInpTok(in, Comma);
   pweight = ParseFloat(in);
   AcceptInpTok(in, Comma);
   vweight = ParseFloat(in);
   AcceptInpTok(in, Comma);
   max_term_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   max_literal_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   pos_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   goal_multiplier = ParseFloat(in);
   AcceptInpTok(in, Comma);
   goal_const = ParseFloat(in);
   AcceptInpTok(in, Comma);
   corrected_eq = ParseBool(in);

   PARSE_OPTIONAL_AV_PENALTY(in, app_var_mult);

   AcceptInpTok(in, CloseBracket);

   return CRGDWeightInit(prio_fun, ocb, state->axioms,
                         conj_multiplier, fweight, cweight, pweight,
                         vweight, max_term_multiplier,
                         max_literal_multiplier, pos_multiplier,
                         goal_multiplier, goal_const, corrected_eq,
                         app_var_mult);
}


/*-----------------------------------------------------------------------
//
// Function: CRGDWeightCompute()
//
//   Compute the ConjectureRelativeGDWeight of a clause. Maximal
//   terms and literals are only marked if a max multiplier is not 1
//   (as Clauseweight and GDWeight never mark them, and marking
//   orients the equations earlier, which can change the order of
//   rewrite steps in proofs).
//
// Global Variables: -
//
// Side Effects    : Memory operations (at the first call), may mark
//                   maximal terms.
//
/----------------------------------------------------------------------*/

double CRGDWeightCompute(void* data, Clause_p clause)
{
   CRGDWeightParam_p local = data;
   Eqn_p  handle;
   double res = 0;

   if(!local->initialized)
   {
      crgd_init(local);
   }
   if(local->max_term_multiplier != 1 || local->max_literal_multiplier != 1)
   {
      ClauseCondMarkMaximalTerms(local->ocb, clause);
   }
   for(handle = clause->literals; handle; handle = handle->next)
   {
      res += crgd_literal_weight(handle, local);
   }
   return res;
}


/*-----------------------------------------------------------------------
//
// Function: CRGDWeightExit()
//
//   Free the data of a ConjectureRelativeGDWeight WFCB.
//
// Global Variables: -
//
// Side Effects    : Memory operations
//
/----------------------------------------------------------------------*/

void CRGDWeightExit(void* data)
{
   CRGDWeightParam_p junk = data;

   if(junk->fweights)
   {
      SizeFree(junk->fweights, junk->flimit*sizeof(double));
   }
   CRGDWeightParamCellFree(junk);
}

/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
