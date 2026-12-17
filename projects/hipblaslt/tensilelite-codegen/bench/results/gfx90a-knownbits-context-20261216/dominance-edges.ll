target datalayout = "e-p:64:64"

define i32 @duplicate_edge(i32 %input) {
entry:
  %value = add i32 %input, 1
  %is_zero = icmp eq i32 %value, 0
  br i1 %is_zero, label %merge, label %merge
merge:
  %from_duplicate_edges = or i32 %value, 1
  ret i32 %from_duplicate_edges
unreachable_block:
  %from_dead_block = and i32 %value, 3
  ret i32 %from_dead_block
}

define i32 @loop_with_critical_edge(i32 %input, i32 %rhs) {
entry:
  %value = and i32 %input, 15
  %is_below_limit = icmp ult i32 %value, 4
  br i1 %is_below_limit, label %loop, label %exit
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %latch ]
  %result = add nuw i32 %i, %value
  %is_done = icmp eq i32 %result, %rhs
  br i1 %is_done, label %exit, label %latch
latch:
  %next = add i32 %i, 1
  br label %loop
exit:
  %out = or i32 %value, 16
  ret i32 %out
unreachable_block:
  %dead = add i32 %value, 12
  ret i32 %dead
}

define i64 @pointer_equality(ptr %p, ptr %q) {
entry:
  %p_as_int = ptrtoint ptr %p to i64
  %equal = icmp eq ptr %p, %q
  br i1 %equal, label %same, label %different
same:
  %same_value = add i64 %p_as_int, 8
  ret i64 %same_value
different:
  %other_value = add i64 %p_as_int, 16
  ret i64 %other_value
}
