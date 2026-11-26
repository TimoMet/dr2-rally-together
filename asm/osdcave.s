.intel_syntax noprefix
# Hooked in the HUD mode switch (Rallycross case, 9 bytes at RVA 0x180c4a). rdi = HUD manager.
# In rally -> RX mode, adds rally HUD elements to the Rallycross element list:
# the co-driver call icons (pace notes) and the stage progress bar.
osd:
  movabs rax, 0x1111111111111111        # &g_shared
  cmp dword ptr [rax], 0                # rally -> RX active
  je 9f
  test dword ptr [rax+0x14], 1          # rally HUD flags: bit 0 pace note icons
  jz 1f
  movabs rdx, 0x2222222222222222        # &type id OsdCodriverCallInterface
  call 5f
1:
  movabs rax, 0x1111111111111111
  test dword ptr [rax+0x14], 2          # bit 1 stage progress bar
  jz 9f
  movabs rdx, 0x3333333333333333        # &type id OsdProgressBarInterface
  call 5f
9:
  lea rcx, [rdi+0x268]                  # original instruction
  movabs rax, 0x7777777777777777        # back to the original code (RVA 0x180c75)
  jmp rax
5:                                      # add one element (rdx = &type id) if missing
  push rbx
  sub rsp, 0x20
  mov rbx, rdx
  lea rcx, [rdi+0x268]
  movabs rax, 0x4444444444444444        # find in a list
  call rax
  test rax, rax
  jnz 6f
  mov rcx, rdi
  mov rdx, rbx
  movabs rax, 0x5555555555555555        # find among all HUD elements
  call rax
  test rax, rax
  jz 6f
  lea rcx, [rdi+0x268]
  mov rdx, rax
  movabs rax, 0x6666666666666666        # list push_back
  call rax
6:
  add rsp, 0x20
  pop rbx
  ret
