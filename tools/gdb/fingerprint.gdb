# Usage (from gdb): source tools/gdb/fingerprint.gdb, then "fingerprint".
#
# Prints a checksum over every thing in the level (position, health, type,
# animation state) plus the player's position and health. Two runs that
# print the same line have identical world state. Used to prove that the
# frame interpolation and savegames leave the simulation untouched.
define fingerprint
  set $t = thinkercap.next
  set $n = 0
  set $sum = 0
  while $t != &thinkercap
    if $t->function.acp1 == (actionf_p1)P_MobjThinker
      set $m = (mobj_t*)$t
      set $sum = $sum + $m->x + 3*$m->y + 7*$m->z + 11*$m->health + 13*$m->type + 17*$m->tics
      set $n = $n + 1
    end
    set $t = $t->next
  end
  printf "leveltime=%d mobjs=%d checksum=%ld player=(%d,%d) health=%d\n", leveltime, $n, $sum, players[0].mo->x, players[0].mo->y, players[0].health
end
