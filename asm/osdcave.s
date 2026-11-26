.intel_syntax noprefix
# Hooked in the HUD mode switch (Rallycross case, 9 bytes at RVA 0x180c4a). rdi = HUD manager.
# Adds the co-driver call HUD element to the Rallycross element list when rally -> RX + pace notes are on.
osd:
  lea rcx, [rdi+0x268]                  # Rallycross element list
  movabs rdx, 0x1111111111111111        # &type id of the co-driver call element
  movabs rax, 0x2222222222222222        # find element in a list
  call rax
  test rax, rax
  jnz 9f                                # already there
  movabs rax, 0x3333333333333333        # &shared state
  cmp dword ptr [rax], 0                # rally -> RX active
  je 9f
  cmp dword ptr [rax+0x10], 0           # pace notes enabled
  je 9f
  mov rcx, rdi
  movabs rdx, 0x1111111111111111
  movabs rax, 0x4444444444444444        # find element among all HUD elements
  call rax
  test rax, rax
  jz 9f
  lea rcx, [rdi+0x268]
  mov rdx, rax
  movabs rax, 0x5555555555555555        # list push_back
  call rax
9:
  lea rcx, [rdi+0x268]                  # original instruction
  movabs rax, 0x6666666666666666        # back to the original code (RVA 0x180c75)
  jmp rax
