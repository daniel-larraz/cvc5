; COMMAND-LINE: --incremental
; EXPECT: sat
; EXPECT: unsat
; EXPECT: sat
; EXPECT: unsat
; EXPECT: sat
; EXPECT: sat
; Literals whose symbols all occur in previous assertions are not solved into
; substitutions by non-clausal simplification in incremental mode.
(set-logic QF_LIA)
(declare-const a Bool)
(declare-const b Bool)
(declare-const x Int)
(declare-const y Int)
(assert (=> a (> x 0)))
(assert (=> b (< y 0)))
(check-sat-assuming (a b))
; retire the activation literal a
(assert (not a))
(check-sat-assuming (a))
; an equality between variables of previous assertions
(assert (= x y))
(check-sat-assuming (b))
(assert (> x 5))
(check-sat-assuming (b))
(check-sat)
(declare-const z Int)
; the symbol z is new, so this is solved
(assert (= z (+ x 1)))
(check-sat-assuming ((> z 6)))
