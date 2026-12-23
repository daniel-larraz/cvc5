/******************************************************************************
 * This file is part of the cvc5 project.
 *
 * Copyright (c) 2009-2026 by the authors listed in the file AUTHORS
 * in the top-level source directory and their institutional affiliations.
 * All rights reserved.  See the file COPYING in the top-level source
 * directory for licensing information.
 * ****************************************************************************
 *
 * Preprocessing pass that lifts if-then-else terms out of theory predicates.
 */

#include "cvc5_private.h"

#ifndef CVC5__PREPROCESSING__PASSES__ITE_LIFT_H
#define CVC5__PREPROCESSING__PASSES__ITE_LIFT_H

#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "expr/node.h"
#include "preprocessing/preprocessing_pass.h"
#include "proof/conv_proof_generator.h"

namespace cvc5::internal {
namespace preprocessing {
namespace passes {

/**
 * Lifts if-then-else terms out of arithmetic equalities and comparisons whose
 * other argument is a variable or constant, e.g.
 *   (= x (ite c t (ite d s r))) ---> (ite c (= x t) (ite d (= x s) (= x r)))
 * This avoids introducing fresh variables for the if-then-else terms during
 * term formula removal. It is applied before simplification, since otherwise
 * equalities such as the one above may be used as substitutions, which moves
 * the if-then-else terms into contexts where they cannot be lifted.
 *
 * An if-then-else tree is not lifted if one of its if-then-else terms, or of
 * the if-then-else terms in its conditions, also occurs in a position where
 * it is not lifted, e.g. under an integer division. Such if-then-else terms
 * are purified during term formula removal anyway, so lifting would only
 * duplicate their encoding. For the same reason, if-then-else trees that
 * contain integer division or modulus terms are not lifted.
 */
class IteLift : public PreprocessingPass
{
 public:
  IteLift(PreprocessingPassContext* preprocContext);

 protected:
  PreprocessingPassResult applyInternal(
      AssertionPipeline* assertionsToPreprocess) override;

 private:
  /** Lift if-then-else terms out of all predicates in n */
  Node convert(TNode n);
  /**
   * Lift if-then-else terms out of n if it is an arithmetic equality or
   * comparison whose other argument is a variable or constant. Returns n
   * otherwise. If proofs are enabled, this records a rewrite step for each
   * single lifting step.
   */
  Node liftAtom(const Node& n);
  /**
   * Whether the if-then-else tree of t is small enough for lifting, i.e. the
   * number of distinct nodes reachable from t via branches of if-then-else
   * terms is bounded. Lifting larger trees, e.g. ones with shared subterms in
   * large if-then-else DAGs, may introduce too many atoms.
   */
  bool isSmallIteTree(TNode t) const;
  /**
   * Whether the if-then-else tree of t, or one of its conditions, contains an
   * if-then-else term that also occurs in a position where it is not lifted,
   * see d_blocked. Computes d_blocked if it has not been computed in the
   * current call of the pass.
   */
  bool hasBlockedIte(TNode t);
  /** Whether n is an atom whose if-then-else children may be lifted */
  bool isLiftableAtom(TNode n) const;
  /** Compute d_blocked for d_assertions */
  void computeBlocked();
  /** The assertions of the current call of the pass, before lifting */
  std::vector<Node> d_assertions;
  /** Whether d_blocked has been computed in the current call of the pass */
  bool d_blockedComputed = false;
  /**
   * Arithmetic if-then-else terms that occur as a child of a term that is
   * neither an if-then-else term nor a liftable atom. Such terms are purified
   * during term formula removal regardless of lifting, so lifting other
   * occurrences only duplicates them.
   */
  std::unordered_set<Node> d_blocked;
  /** Cache for convert */
  std::unordered_map<Node, Node> d_cache;
  /**
   * Cache for liftAtom. This is required since if-then-else terms may share
   * subterms, in which case lifting without a cache takes time exponential in
   * the nesting depth.
   */
  std::unordered_map<Node, Node> d_liftCache;
  /**
   * The term conversion proof generator, if proofs are enabled. It keeps the
   * rewrite steps of all calls of the pass, since they justify assertions
   * preprocessed in earlier calls.
   */
  std::unique_ptr<TConvProofGenerator> d_tpg;
};

}  // namespace passes
}  // namespace preprocessing
}  // namespace cvc5::internal

#endif /* CVC5__PREPROCESSING__PASSES__ITE_LIFT_H */
