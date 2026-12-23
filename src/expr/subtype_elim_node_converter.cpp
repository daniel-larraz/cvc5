/******************************************************************************
 * This file is part of the cvc5 project.
 *
 * Copyright (c) 2009-2026 by the authors listed in the file AUTHORS
 * in the top-level source directory and their institutional affiliations.
 * All rights reserved.  See the file COPYING in the top-level source
 * directory for licensing information.
 * ****************************************************************************
 *
 * Implementation of subtype elimination node conversion
 */

#include "expr/subtype_elim_node_converter.h"

#include "expr/attribute.h"
#include "expr/skolem_manager.h"

using namespace cvc5::internal::kind;

namespace cvc5::internal {

SubtypeElimNodeConverter::SubtypeElimNodeConverter(NodeManager* nm)
    : NodeConverter(nm)
{
}

namespace {
struct SubtypeElimMayChangeTag
{
};
struct SubtypeElimMayChangeComputedTag
{
};
/** Whether SubtypeElimNodeConverter may change a node, see mayChange */
using SubtypeElimMayChangeAttr = expr::Attribute<SubtypeElimMayChangeTag, bool>;
/** Whether SubtypeElimMayChangeAttr has been computed for a node */
using SubtypeElimMayChangeComputedAttr =
    expr::Attribute<SubtypeElimMayChangeComputedTag, bool>;
}  // namespace

bool SubtypeElimNodeConverter::mayChangeApp(TNode n)
{
  // the cases in which postConvert may change n if its children are unchanged
  switch (n.getKind())
  {
    case Kind::ADD:
    case Kind::MULT:
    case Kind::NONLINEAR_MULT:
    case Kind::SUB: return isRealTypeStrict(n.getType());
    case Kind::TO_INTEGER:
    case Kind::IS_INTEGER: return true;
    case Kind::TO_REAL: return isRealTypeStrict(n[0].getType());
    case Kind::DIVISION:
    case Kind::DIVISION_TOTAL:
    case Kind::GEQ:
    case Kind::GT:
    case Kind::LEQ:
    case Kind::LT:
      return isRealTypeStrict(n[0].getType())
             || isRealTypeStrict(n[1].getType());
    default: return false;
  }
}

bool SubtypeElimNodeConverter::mayChange(TNode n)
{
  SubtypeElimMayChangeAttr mca;
  SubtypeElimMayChangeComputedAttr mcca;
  if (n.getAttribute(mcca))
  {
    return n.getAttribute(mca);
  }
  std::unordered_set<TNode> visited;
  std::vector<Node> visit{n};
  do
  {
    Node cur = visit.back();
    if (cur.getAttribute(mcca))
    {
      visit.pop_back();
      continue;
    }
    // the original form of a skolem, which is converted as well
    Node orig;
    SkolemId id;
    if (cur.isVar() && !SkolemManager::isSkolemFunction(cur, id, orig))
    {
      orig = Node::null();
    }
    bool isParam = cur.getMetaKind() == metakind::PARAMETERIZED;
    if (visited.insert(cur).second)
    {
      // visit the same terms as NodeConverter::convert and postConvert
      if (isParam)
      {
        visit.push_back(cur.getOperator());
      }
      visit.insert(visit.end(), cur.begin(), cur.end());
      if (!orig.isNull())
      {
        visit.push_back(orig);
      }
      continue;
    }
    visit.pop_back();
    bool ret = mayChangeApp(cur);
    if (!ret && isParam)
    {
      ret = cur.getOperator().getAttribute(mca);
    }
    for (size_t i = 0, nchild = cur.getNumChildren(); !ret && i < nchild; ++i)
    {
      ret = cur[i].getAttribute(mca);
    }
    if (!ret && !orig.isNull())
    {
      ret = orig.getAttribute(mca);
    }
    cur.setAttribute(mca, ret);
    cur.setAttribute(mcca, true);
  } while (!visit.empty());
  return n.getAttribute(mca);
}

bool SubtypeElimNodeConverter::isRealTypeStrict(TypeNode tn)
{
  return tn.isReal();
}

Node SubtypeElimNodeConverter::postConvert(Node n)
{
  Kind k = n.getKind();
  bool convertToRealChildren = false;
  if (k == Kind::ADD || k == Kind::MULT || k == Kind::NONLINEAR_MULT
      || k == Kind::SUB)
  {
    convertToRealChildren = isRealTypeStrict(n.getType());
  }
  else if (k == Kind::TO_INTEGER || k == Kind::IS_INTEGER)
  {
    // always ensure that the arguments of these operators are Real
    convertToRealChildren = true;
  }
  else if (k == Kind::TO_REAL && isRealTypeStrict(n[0].getType()))
  {
    // TO_REAL is strictly Int -> Real. If its argument is already Real, the
    // application is the identity and is eliminated here. Note this occurs
    // e.g. if the user writes (to_real t) for a Real term t, which cvc5 permits
    // when strict parsing is disabled.
    return n[0];
  }
  else if (k == Kind::DIVISION || k == Kind::DIVISION_TOTAL || k == Kind::GEQ
           || k == Kind::GT || k == Kind::LEQ || k == Kind::LT)
  {
    // Each of the above terms we allow overloading (both arguments Int, or both
    // arguments Real) but not mixing arithmetic types.
    // This means that we allow real division between integer terms here, in
    // contrast to the SMT-LIB standard which only defines real division for
    // real terms. We do so to allow rational constants e.g. (/ 1 3) to be
    // represented as division terms, which avoids the need for logic-specific
    // parsing of the syntax for rational values in SMT-LIB.
    convertToRealChildren =
        isRealTypeStrict(n[0].getType()) || isRealTypeStrict(n[1].getType());
  }
  // note that EQUAL is strictly typed so we don't need to handle it here
  if (convertToRealChildren)
  {
    std::vector<Node> children;
    bool childChanged = false;
    for (const Node& nc : n)
    {
      if (nc.getType().isInteger())
      {
        childChanged = true;
        if (nc.isConst())
        {
          // we convert constant integers to constant reals
          children.push_back(d_nm->mkConstReal(nc.getConst<Rational>()));
        }
        else
        {
          // otherwise, use TO_REAL
          children.push_back(d_nm->mkNode(Kind::TO_REAL, nc));
        }
      }
      else
      {
        children.push_back(nc);
      }
    }
    if (!childChanged)
    {
      return n;
    }
    return d_nm->mkNode(k, children);
  }
  // convert skolems as well, e.g. the purify skolem for (> 1 0.0) becomes the
  // purify skolem for (> 1.0 0.0).
  if (n.isVar())
  {
    SkolemManager* skm = d_nm->getSkolemManager();
    SkolemId id;
    Node cacheVal;
    if (skm->isSkolemFunction(n, id, cacheVal))
    {
      Node cacheValc = convert(cacheVal);
      if (cacheValc != cacheVal)
      {
        return skm->mkSkolemFunction(id, cacheValc);
      }
    }
  }
  return n;
}

}  // namespace cvc5::internal
