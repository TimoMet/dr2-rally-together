.intel_syntax noprefix
# Hooked at the entry of the game's "set current event" function (rcx = manager, edx = index, r8 = event).
# Every path that picks the event to run (new event, edited settings, championship start) goes through it,
# so the event becomes rallycross without opening and applying its settings.
set:
  push rax
  push rcx
  push r9
  movabs rax, 0x1122334455667788     # &g_shared (patched at runtime)
  cmp dword ptr [rax], 0             # g_shared.rx_active
  je 9f
  test r8, r8
  jz 9f
  mov dword ptr [r8+0x18], 1         # event type: rallycross
  mov r9d, dword ptr [rax+4]         # g_shared.laps (0 = leave untouched)
  mov rcx, qword ptr [r8+0x60]       # heat descriptors
  mov eax, dword ptr [r8+0x70]       # number of heats
  test rcx, rcx
  jz 9f
  test eax, eax
  jz 9f
1:
  cmp dword ptr [rcx+0x28], 1        # RallycrossStageType == Invalid (rally route)
  jne 2f
  mov dword ptr [rcx+0x28], 4        # -> Final
  mov dword ptr [rcx+0x1b0], 1
  mov dword ptr [rcx+0x1b4], 0
  test r9d, r9d
  jz 2f
  mov dword ptr [rcx+0x194], r9d     # number of laps
2:
  add rcx, 0x210
  dec eax
  jnz 1b
9:
  pop r9
  pop rcx
  pop rax
  mov qword ptr [rsp+8], rbx         # original instructions
  push rdi
  .byte 0xe9
  .long 0                            # jmp back to entry+6 (patched)
