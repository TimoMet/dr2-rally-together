.intel_syntax noprefix
# Replaces 8 bytes at RVA 0x18793a (race preparation of the HUD manager, rdi = osd, rbx = gm, esi = 0).
# Original: osd+0xb7 ("rally HUD": co-driver calls, stage progress bar, splits) = (discipline == rally).
# In rally -> RX mode, an RX race on a point-to-point route also gets the rally HUD flag.
b7:
  cmp dword ptr [rbx+0x18], esi      # original test: discipline == 0 (rally)
  sete al
  je 9f
  cmp dword ptr [rbx+0x18], 1        # rallycross ?
  jne 9f
  movabs r11, 0x1111111111111111     # &g_shared
  cmp dword ptr [r11], 0             # rally -> RX active
  je 8f
  cmp dword ptr [r11+0x14], 0        # rally HUD flags (icons / progress bar)
  je 8f
  mov rcx, rbx
  movabs r11, 0x2222222222222222     # route is a circuit ? (al = 1)
  call r11
  xor al, 1                          # point-to-point -> 1
  jmp 9f
8:
  xor eax, eax
9:
  movabs r11, 0x3333333333333333     # back: mov [rdi+0xb7], al
  jmp r11
