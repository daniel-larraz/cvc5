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

#include "preprocessing/passes/ite_lift.h"

#include <unordered_set>

#include "expr/attribute.h"
#include "expr/node_algorithm.h"
#include "options/smt_options.h"
#include "preprocessing/assertion_pipeline.h"

namespace cvc5::internal {
namespace preprocessing {
namespace passes {

namespace {

/**
 * The maximum number of distinct nodes in the if-then-else tree of a term that
 * we lift, see IteLift::isSmallIteTree.
 */
constexpr size_t kMaxIteTreeSize = 32;

struct HasArithIteTag
{
};
struct HasArithIteComputedTag
{
};
/**
 * Whether a term contains an arithmetic if-then-else term, and whether this has
 * been computed. We use Boolean attributes, which are stored together in a
 * single entry per node, rather than a new entry for every node visited.
 */
using HasArithIteAttr = expr::Attribute<HasArithIteTag, bool>;
using HasArithIteComputedAttr = expr::Attribute<HasArithIteComputedTag, bool>;

/**
 * Whether n contains an arithmetic if-then-else term, outside of closures.
 * This is cached in attributes, so that assertions without such terms are
 * skipped cheaply on every call of the pass.
 */
bool hasArithIte(TNode n)
{
  if (n.getAttribute(HasArithIteComputedAttr()))
  {
    return n.getAttribute(HasArithIteAttr());
  }
  std::vector<TNode> visit{n};
  while (!visit.empty())
  {
    TNode cur = visit.back();
    if (cur.getAttribute(HasArithIteComputedAttr()))
    {
      visit.pop_back();
      continue;
    }
    bool has = cur.getKind() == Kind::ITE && cur.getType().isRealOrInt();
    if (!has && !cur.isClosure())
    {
      bool ready = true;
      for (const Node& c : cur)
      {
        if (!c.getAttribute(HasArithIteComputedAttr()))
        {
          visit.push_back(c);
          ready = false;
        }
        else if (c.getAttribute(HasArithIteAttr()))
        {
          has = true;
        }
      }
      if (!ready && !has)
      {
        continue;
      }
    }
    visit.pop_back();
    cur.setAttribute(HasArithIteAttr(), has);
    cur.setAttribute(HasArithIteComputedAttr(), true);
  }
  return n.getAttribute(HasArithIteAttr());
}

/**
 * Whether n contains an integer division or modulus term. These are purified
 * during term formula removal regardless of lifting, which therefore does not
 * avoid their encoding but duplicates the atoms that contain them.
 */
bool hasIntDivMod(TNode n)
{
  return expr::hasSubtermKinds({Kind::INTS_DIVISION,
                                Kind::INTS_MODULUS,
                                Kind::INTS_DIVISION_TOTAL,
                                Kind::INTS_MODULUS_TOTAL},
                               n);
}

/** Whether n is an arithmetic equality or comparison */
bool isArithAtom(TNode n)
{
  Kind k = n.getKind();
  return (k == Kind::EQUAL || k == Kind::GEQ || k == Kind::GT || k == Kind::LEQ
          || k == Kind::LT)
         && n[0].getType().isRealOrInt();
}

}  // namespace

IteLift::IteLift(PreprocessingPassContext* preprocContext)
    : PreprocessingPass(preprocContext, "ite-lift")
{
  if (options().smt.produceProofs)
  {
    d_tpg = std::make_unique<TConvProofGenerator>(d_env,
                                                  nullptr,
                                                  TConvPolicy::FIXPOINT,
                                                  TConvCachePolicy::NEVER,
                                                  "IteLift::tpg");
  }
}

PreprocessingPassResult IteLift::applyInternal(
    AssertionPipeline* assertionsToPreprocess)
{
  // d_blocked is computed for the assertions before lifting when it is first
  // needed, see hasBlockedIte
  d_assertions.assign(assertionsToPreprocess->begin(),
                      assertionsToPreprocess->end());
  d_blockedComputed = false;
  PreprocessingPassResult res = PreprocessingPassResult::NO_CONFLICT;
  for (size_t i = 0, size = assertionsToPreprocess->size(); i < size; ++i)
  {
    Node a = (*assertionsToPreprocess)[i];
    Node an = convert(a);
    if (an != a)
    {
      assertionsToPreprocess->replace(i, an, d_tpg.get());
      if (assertionsToPreprocess->isInConflict())
      {
        res = PreprocessingPassResult::CONFLICT;
        break;
      }
    }
  }
  // the caches would otherwise keep all preprocessed assertions alive in
  // incremental mode
  d_cache.clear();
  d_liftCache.clear();
  d_blocked.clear();
  d_assertions.clear();
  return res;
}

Node IteLift::convert(TNode n)
{
  if (!hasArithIte(n))
  {
    return n;
  }
  std::unordered_map<Node, Node>::iterator it = d_cache.find(n);
  if (it != d_cache.end())
  {
    return it->second;
  }
  Node ret = n;
  // we do not lift if-then-else terms in quantified formulas
  if (n.getNumChildren() > 0 && !n.isClosure())
  {
    std::vector<Node> children;
    if (n.getMetaKind() == kind::metakind::PARAMETERIZED)
    {
      children.push_back(n.getOperator());
    }
    bool childChanged = false;
    for (const Node& nc : n)
    {
      Node ncc = convert(nc);
      childChanged = childChanged || ncc != nc;
      children.push_back(ncc);
    }
    if (childChanged)
    {
      ret = nodeManager()->mkNode(n.getKind(), children);
    }
    ret = liftAtom(ret);
  }
  d_cache[n] = ret;
  return ret;
}

Node IteLift::liftAtom(const Node& n)
{
  // We only consider arithmetic equalities and comparisons. For these, lifting
  // avoids introducing arithmetic variables for if-then-else terms, and the
  // lifting steps can be reconstructed by RARE rewrite rules in proofs. For
  // other types, e.g. arrays, lifting may instead prevent simplifications such
  // as substituting x by ite(c, t, s) based on the equality (= x (ite c t s)).
  if (!isArithAtom(n))
  {
    return n;
  }
  std::unordered_map<Node, Node>::iterator it = d_liftCache.find(n);
  if (it != d_liftCache.end())
  {
    return it->second;
  }
  Node ret = n;
  for (size_t i = 0; i < 2; i++)
  {
    const Node& other = n[1 - i];
    if (n[i].getKind() == Kind::ITE && (other.isVar() || other.isConst())
        && isSmallIteTree(n[i]) && !hasIntDivMod(n[i]) && !hasBlockedIte(n[i]))
    {
      // P(x, ite(c, t, s)) ---> ite(c, P(x, t), P(x, s)), where P(x, t) and
      // P(x, s) are lifted recursively
      NodeManager* nm = nodeManager();
      std::vector<Node> children(n.begin(), n.end());
      std::vector<Node> branches;
      std::vector<Node> liftedBranches;
      for (size_t j = 1; j <= 2; j++)
      {
        children[i] = n[i][j];
        branches.push_back(nm->mkNode(n.getKind(), children));
        liftedBranches.push_back(liftAtom(branches.back()));
      }
      if (d_tpg != nullptr)
      {
        // justify the single lifting step, which is expected to be
        // reconstructed by the RARE rewrite rules for lifting if-then-else
        Node lifted = nm->mkNode(Kind::ITE, n[i][0], branches[0], branches[1]);
        d_tpg->addRewriteStep(
            n, lifted, nullptr, false, TrustId::PREPROCESS_ITE_LIFT);
      }
      ret =
          nm->mkNode(Kind::ITE, n[i][0], liftedBranches[0], liftedBranches[1]);
      break;
    }
  }
  d_liftCache[n] = ret;
  return ret;
}

bool IteLift::isSmallIteTree(TNode t) const
{
  // count the distinct nodes reachable from t via branches of if-then-else
  // terms, which bounds the number of atoms introduced by lifting
  std::unordered_set<TNode> visited;
  std::vector<TNode> visit{t};
  while (!visit.empty())
  {
    TNode cur = visit.back();
    visit.pop_back();
    if (!visited.insert(cur).second)
    {
      continue;
    }
    if (visited.size() > kMaxIteTreeSize)
    {
      return false;
    }
    if (cur.getKind() == Kind::ITE)
    {
      visit.push_back(cur[1]);
      visit.push_back(cur[2]);
    }
  }
  return true;
}

bool IteLift::isLiftableAtom(TNode n) const
{
  if (!isArithAtom(n))
  {
    return false;
  }
  for (size_t i = 0; i < 2; i++)
  {
    const Node& other = n[1 - i];
    if (n[i].getKind() == Kind::ITE && (other.isVar() || other.isConst()))
    {
      return true;
    }
  }
  return false;
}

void IteLift::computeBlocked()
{
  d_blockedComputed = true;
  std::unordered_set<TNode> visited;
  std::vector<TNode> visit(d_assertions.begin(), d_assertions.end());
  while (!visit.empty())
  {
    TNode cur = visit.back();
    visit.pop_back();
    if (!visited.insert(cur).second || cur.isClosure() || !hasArithIte(cur))
    {
      continue;
    }
    bool blocking = cur.getKind() != Kind::ITE && !isLiftableAtom(cur);
    for (const Node& c : cur)
    {
      if (blocking && c.getKind() == Kind::ITE && c.getType().isRealOrInt())
      {
        d_blocked.insert(c);
      }
      visit.push_back(c);
    }
  }
}

bool IteLift::hasBlockedIte(TNode t)
{
  if (!d_blockedComputed)
  {
    computeBlocked();
  }
  if (d_blocked.empty())
  {
    return false;
  }
  // the if-then-else terms in the tree of t, i.e. reachable via branches
  std::unordered_set<TNode> visited;
  std::vector<TNode> visit{t};
  std::vector<TNode> conditions;
  while (!visit.empty())
  {
    TNode cur = visit.back();
    visit.pop_back();
    if (!visited.insert(cur).second || cur.getKind() != Kind::ITE)
    {
      continue;
    }
    if (d_blocked.find(cur) != d_blocked.end())
    {
      return true;
    }
    conditions.push_back(cur[0]);
    visit.push_back(cur[1]);
    visit.push_back(cur[2]);
  }
  // the if-then-else terms in the conditions of the tree, at any depth, since
  // lifting duplicates the conditions
  visited.clear();
  while (!conditions.empty())
  {
    TNode cur = conditions.back();
    conditions.pop_back();
    if (!visited.insert(cur).second || cur.isClosure() || !hasArithIte(cur))
    {
      continue;
    }
    if (cur.getKind() == Kind::ITE && d_blocked.find(cur) != d_blocked.end())
    {
      return true;
    }
    conditions.insert(conditions.end(), cur.begin(), cur.end());
  }
  return false;
}

}  // namespace passes
}  // namespace preprocessing
}  // namespace cvc5::internal
