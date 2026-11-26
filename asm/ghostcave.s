.intel_syntax noprefix
# Replaces the first 10 bytes of the game's "set ghost flags" function (rcx = car physics, edx = flag mask,
# RVA 0xda6460). With forced collisions on (rally -> RX race), only the bits of keep_mask can make a car
# a ghost (start-grid overlap and respawn); the other reasons are noted in seen_mask for the log.
ghost:
  movabs rax, 0x1111111111111111     # &g_shared
  cmp dword ptr [rax+0x38], 1        # ghost control: 1 = forced collisions
  jne 8f
  lock or dword ptr [rax+0x3c], edx  # seen_mask (diagnostic)
  and edx, dword ptr [rax+0x40]      # keep_mask
  jnz 8f
  ret                                # nothing left to set: the car stays solid
8:
  mov qword ptr [rsp+8], rbx         # original instructions
  mov qword ptr [rsp+0x10], rbp
  movabs rax, 0x2222222222222222     # back to RVA 0xda646a
  jmp rax
