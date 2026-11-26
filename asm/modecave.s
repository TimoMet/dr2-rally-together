.intel_syntax noprefix
mode:
  mov dword ptr [rcx+0x150], edx     # instruction d'origine
  push rax
  movabs rax, 0x1122334455667788     # &g_shared.mode_obj
  mov qword ptr [rax], rcx
  pop rax
  ret
