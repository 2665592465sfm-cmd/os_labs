set pagination off
set confirm off
set print pretty on
set trace-commands on
set architecture riscv:rv64
target remote localhost:1238
thbreak *page_insert
continue
printf "FIRST PAGE INSERT ENTRY\n"
set $root = (unsigned long *)$a0
set $mapped = (struct Page *)$a1
set $insert_return = $ra
p/x $a2
p/x $a3
p $mapped->ref
if !($a2 == 0 && $mapped->ref == 0)
  printf "FAIL: expected first check_pgdir insertion\n"
  quit 1
end
thbreak *$insert_return
continue
printf "FIRST PAGE INSERT RETURN\n"
p $mapped->ref
p/x $root[0]
set $middle = (unsigned long *)((($root[0] >> 10) << 12) + va_pa_offset)
set $leaf = (unsigned long *)((($middle[0] >> 10) << 12) + va_pa_offset)
p/x $leaf[0]
if !($a0 == 0 && $mapped->ref == 1 && ($leaf[0] & 1) && ($leaf[0] >> 10) == (($mapped - pages) + nbase))
  printf "FAIL: PPN/ref after insertion\n"
  quit 1
end
thbreak kern/mm/pmm.c:374
continue
printf "FIRST PAGE REMOVE ENTRY\n"
p $mapped->ref
if !($mapped->ref == 2)
  printf "FAIL: expected aliased page before removal\n"
  quit 1
end
set $remove_steps = 0
while (($mapped->ref != 1 || $leaf[0] != 0) && $remove_steps < 300)
  si
  set $remove_steps = $remove_steps + 1
end
printf "FIRST PAGE REMOVE EFFECTS\n"
p $remove_steps
p $mapped->ref
p/x $leaf[0]
if !($mapped->ref == 1 && $leaf[0] == 0)
  printf "FAIL: remove cleared PTE and retained referenced page\n"
  quit 1
end
printf "PASS: mappings - actual insertion, PPN/ref and alias removal\n"
detach
quit
