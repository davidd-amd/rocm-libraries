define i32 @sum_loop(i32 %initial, i32 %delta, i32 %count, i32 %mask) {
entry:
  %start = icmp eq i32 %count, 0
  br i1 %start, label %exit, label %loop
loop:
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %acc = phi i32 [ %initial, %entry ], [ %updated, %loop ]
  %n = add i32 %i, %acc
  %select = and i32 %n, %mask
  %updated = add i32 %delta, %select
  %next = add i32 %i, 1
  %again = icmp ult i32 %next, %count
  br i1 %again, label %loop, label %exit
exit:
  %out = phi i32 [ %initial, %entry ], [ %updated, %loop ]
  ret i32 %out
}
