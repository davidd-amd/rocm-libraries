declare i32 @callee(i32, i32)

define i32 @diamond(i32 %x, i32 %y, i32 %z) {
entry:
  %take = icmp ugt i32 %x, %y
  br i1 %take, label %left, label %right
left:
  %r = call i32 @callee(i32 %x, i32 %z)
  %l = add i32 %r, %y
  br label %merge
right:
  %s = call i32 @callee(i32 %y, i32 %x)
  %b = xor i32 %s, %z
  br label %merge
merge:
  %v = phi i32 [ %l, %left ], [ %b, %right ]
  %sum = add i32 %v, %x
  ret i32 %sum
}

define i64 @integer_subregisters(i64 %x, i32 %y, i32 %i) {
entry:
  %head = trunc i64 %x to i32
  %cmp = icmp sgt i32 %head, %y
  br i1 %cmp, label %left, label %right
left:
  %a = lshr i64 %x, 32
  %a32 = trunc i64 %a to i32
  %called = call i32 @callee(i32 %a32, i32 %i)
  %value = add i32 %called, %head
  br label %exit
right:
  %calc = add i32 %head, %i
  br label %exit
exit:
  %tail = phi i32 [ %value, %left ], [ %calc, %right ]
  %hi = zext i32 %tail to i64
  %packed = shl i64 %hi, 32
  %lo = and i64 %x, 4294967295
  %ret = or i64 %packed, %lo
  ret i64 %ret
}
