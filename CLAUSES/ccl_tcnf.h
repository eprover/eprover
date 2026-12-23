/*-----------------------------------------------------------------------

  File  : ccl_tcnf.h

  Author: Stephan Schulz

  Contents

  Functions implementing the CNF conversion of first order formulae
  encoded as terms.

  Copyright 2003-2019 by the author.
  This code is released under the GNU General Public Licence and
  the GNU Lesser General Public License.
  See the file COPYING in the main E directory for details..
  Run "eprover -h" for contact information.

  Changes

  Created: Fri May 20 09:45:25 CEST 2005

-----------------------------------------------------------------------*/

#ifndef CCL_TCNF

#define CCL_TCNF

#include <clb_numxtrees.h>
#include <ccl_tformulae.h>
#include <ccl_clausesets.h>
#include <ccl_formulasets.h>

/*---------------------------------------------------------------------*/
/*                    Data type declarations                           */
/*---------------------------------------------------------------------*/

/* Miniscoping algorithm used during clausification */

typedef enum
{
   MSClassic,   /* Top-down, TFormulaMiniScope3() */
   MSBottomUp   /* Bottom-up with free-variable sets, TFormulaMiniScope4() */
}MiniScopeMode;

#define DEFAULT_MINISCOPE_MODE MSBottomUp

/* Skolemization: arguments of the Skolem term for an existential
   quantor */

typedef enum
{
   SKOuter,     /* All universally quantified variables in scope */
   SKInner      /* Only those the existential subformula depends on
                   (its free variables, with the arguments of enclosing
                   Skolem terms for enclosing existential variables) */
}SkolemMode;

#define DEFAULT_SKOLEM_MODE SKOuter

/* Skolemization in proof objects: one step per formula, listing all
   new Skolem symbols, or one step per existential quantor (with the
   eliminated variable and its Skolem term), as the TPTP derivation
   standard suggests. The latter archives every intermediate formula,
   so proof objects can become very large. */

typedef enum
{
   SKPSingle,
   SKPStepwise
}SkolemProofMode;

#define DEFAULT_SKOLEM_PROOF_MODE SKPSingle

/* Default maximal size of miniscoped subformulas. This value (also
   TFORM_MINISCOPE_LIMIT_STR) is effectively no limit. */
#define DEFAULT_MINISCOPE_LIMIT 2147483648L


/*---------------------------------------------------------------------*/
/*                Exported Functions and Variables                     */
/*---------------------------------------------------------------------*/

extern char* MiniScopeModeNames[];
extern char* SkolemModeNames[];
extern char* SkolemProofModeNames[];
extern SkolemProofMode SkolemProof;
CHEAP_PERF_CTR_DECL(MiniScopeTimer);
CHEAP_PERF_CTR_DECL(SkolemTimer);

#define TFORM_MANY_CLAUSES LONG_MAX
#define TFORM_MANY_LIMIT   1024

long       TFormulaEstimateClauses(TB_p bank, TFormula_p form, bool pos);

TFormula_p TFormulaDefRename(TB_p bank, TFormula_p form, int polarity,
                             NumXTree_p *defs, PStack_p renamed_forms);
void TFormulaFindDefs(TB_p bank, TFormula_p form, int polarity,
                      long def_limit, NumXTree_p *defs,
                      PStack_p renamed_forms);
TFormula_p TFormulaCopyDef(TB_p bank, TFormula_p form, long blocked,
                           NumXTree_p *defs, PStack_p defs_used);

TFormula_p TFormulaNegAlloc(TB_p terms, TFormula_p form);

TFormula_p TFormulaExpandLiterals(TB_p terms, TFormula_p form);

TFormula_p TFormulaSimplify(TB_p terms, TFormula_p form, long quopt_limit);

TFormula_p TFormulaNNF(TB_p terms, TFormula_p form, int polarity);

TFormula_p TFormulaMiniScope(TB_p terms,  TFormula_p form);
TFormula_p TFormulaMiniScope4(TB_p terms, TFormula_p form,
                              long miniscope_limit);

TFormula_p TFormulaVarRename(TB_p terms, TFormula_p form);

TFormula_p TFormulaSkolemizeOutermost(TB_p terms, TFormula_p form);
void       WTFormulaSkolemizeSteps(WFormula_p form, TB_p terms,
                                   SkolemMode skolem_mode,
                                   FormulaSet_p archive);

TFormula_p TFormulaDistributeDisjunctions(TB_p terms, TFormula_p form);

TFormula_p TFormulaSimplifyDecoded(TB_p terms, TFormula_p form);

void WTFormulaConjunctiveNF(WFormula_p form, TB_p terms);
/* void WTFormulaConjunctiveNF2(WFormula_p form, TB_p terms, */
/*                              long miniscope_limit, */
/*                              bool fool_unroll); */
void WTFormulaConjunctiveNF3(WFormula_p form, TB_p terms,
                             long miniscope_limit,
                             MiniScopeMode miniscope_mode,
                             SkolemMode skolem_mode,
                             bool fool_unroll,
                             FormulaSet_p archive);


#endif

/*---------------------------------------------------------------------*/
/*                        End of File                                  */
/*---------------------------------------------------------------------*/
