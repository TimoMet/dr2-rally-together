.intel_syntax noprefix
rx:
  push rax
  movabs rax, 0x1122334455667788     # &g_shared (patché à l'exécution)
  cmp dword ptr [rax], 0             # g_shared.rx_active
  je 9f
  mov dword ptr [rdx+0x18], 1        # type d'événement : rallycross
  push rcx
  push r8
  mov r8d, dword ptr [rax+4]         # g_shared.laps (0 = ne pas toucher)
  mov rcx, qword ptr [rdx+0x60]      # descripteurs de manche
  mov eax, dword ptr [rdx+0x70]      # nombre de manches
  test eax, eax
  jz 8f
1:
  cmp dword ptr [rcx+0x28], 1        # RallycrossStageType == Invalid (route rally)
  jne 2f
  mov dword ptr [rcx+0x28], 4        # -> Final
  mov dword ptr [rcx+0x1b0], 1
  mov dword ptr [rcx+0x1b4], 0
  test r8d, r8d
  jz 2f
  mov dword ptr [rcx+0x194], r8d     # nombre de tours
2:
  add rcx, 0x210
  dec eax
  jnz 1b
8:
  pop r8
  pop rcx
9:
  pop rax
  mov eax, dword ptr [rdx+0x18]      # instructions d'origine
  mov dword ptr [rsp+0x38], eax
  .byte 0xe9
  .long 0                            # jmp retour (patché)
