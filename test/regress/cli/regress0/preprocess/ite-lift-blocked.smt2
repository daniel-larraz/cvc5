; COMMAND-LINE: --incremental
; EXPECT: sat
; EXPECT: unsat
(set-logic QF_LIA)
(declare-const x Int)
(declare-const y Int)
(declare-const c Bool)
(declare-const d Bool)
(declare-const z Int)
; the if-then-else term also occurs under an integer division, so it is not
; lifted out of the equality, and neither is the if-then-else term whose
; condition contains it
(assert (= x (ite c (+ y 1) (- y 1))))
(assert (= (div (ite c (+ y 1) (- y 1)) 2) 3))
(assert (>= x (ite (> (ite c (+ y 1) (- y 1)) 6) 0 1)))
(assert (> y 7))
; the if-then-else term contains an integer division, so it is not lifted
(assert (= z (ite d (div y 3) (+ (div y 3) 1))))
(assert (>= z 3))
(check-sat)
(assert (or c d))
(assert (not c))
(assert (= d (> y 8)))
(check-sat)
