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
#include "cvc5_private.h"

#ifndef CVC5__PROOF__EXPR__SUBTYPE_ELIM_NODE_CONVERTER_H
#define CVC5__PROOF__EXPR__SUBTYPE_ELIM_NODE_CONVERTER_H

#include "expr/node.h"
#include "expr/node_converter.h"
#include "expr/type_node.h"

namespace cvc5::internal {

/**
 * This converts a node into one that does not involve (arithmetic) subtyping.
 * In particular, all applications of arithmetic symbols that involve at least
 * one (strict) Real child are such that all children are cast to real.
 * Moreover, applications of TO_REAL to Real terms are eliminated, since
 * TO_REAL is strictly a function from Int to Real.
 *
 * Note this converter is necessary since our type rules for arithmetic
 * operators are more permissive internally than in SMT-LIB, since e.g. ADD
 * can mix Int and Real children.
 */
class SubtypeElimNodeConverter : public NodeConverter
{
 public:
  SubtypeElimNodeConverter(NodeManager* nm);
  ~SubtypeElimNodeConverter() {}
  /** convert node n as described above during post-order traversal */
  Node postConvert(Node n) override;
  /**
   * Returns false if converting n has no effect. This is the case if n has
   * no subterm (including operators and the original forms of skolems) that
   * postConvert changes. The result is cached on the nodes, so that this check
   * is cheaper than converting n when it is called for many terms that share
   * subterms.
   */
  static bool mayChange(TNode n);

 private:
  /** Whether postConvert may change n, assuming its children are unchanged */
  static bool mayChangeApp(TNode n);
  /** Is real type (not integer)? */
  static bool isRealTypeStrict(TypeNode tn);
};

}  // namespace cvc5::internal

#endif
