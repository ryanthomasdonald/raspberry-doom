# limits.gdb - drive the stress map (stressmap.py) past every one of DOOM's
# old static limits and report how far each went. Run on a build of the
# engine with the map: gdb -batch -x limits.gdb --args rdoom -iwad stress.wad
# -warp 1 1 (with RDOOM_FAKE_FRAME set so the run ends on its own).
#
# Line numbers match stressmap.py: 0 = W1 perpetual platforms (tag 1, 788
# sectors), 1..24 = SR switches (one pillar each), 25 = W1 fast crushers
# (tag 2, 788 sectors);
# the gap between four pillars is at (968, 968).
set pagination off
set confirm off
break P_Ticker if leveltime == 10
run
delete

# what the last frame needed (vanilla limits: 128 visplanes, 256
# drawsegs, 128 sprites, 64 scrolling walls)
printf "LIMIT visplanes %d (vanilla 128)\n", numvisplanes
printf "LIMIT drawsegs %d (vanilla 256)\n", ds_p - drawsegs
printf "LIMIT vissprites %d (vanilla 128)\n", vissprite_p - vissprites
printf "LIMIT openings %d (vanilla 20480)\n", lastopening - openings
# (v1.7.0: scrolling walls are scroller thinkers, as in Boom)
set $n = 0
set $t = thinkercap.next
while $t != &thinkercap
  if $t->function.acp1 == (actionf_p1)T_Scroll
    set $n = $n + 1
  end
  set $t = $t->next
end
printf "LIMIT scrollers %d (vanilla 64)\n", $n

# 800 moving floors and 800 crushers
call P_CrossSpecialLine(&lines[0], 0, players[0].mo, 0)
call P_CrossSpecialLine(&lines[25], 0, players[0].mo, 0)
# (v1.7.0: the active lists are PrBoom+'s linked lists)
set $n = 0
set $p = activeplats
while $p != 0
  set $n = $n + 1
  set $p = $p->next
end
printf "LIMIT plats %d (vanilla 30)\n", $n
set $n = 0
set $p = activeceilings
while $p != 0
  set $n = $n + 1
  set $p = $p->next
end
printf "LIMIT ceilings %d (vanilla 30)\n", $n

# 24 switches pressed at once
set $i = 1
while $i <= 24
  call P_UseSpecialLine(players[0].mo, &lines[$i], 0, 0)
  set $i = $i + 1
end
set $n = 0
set $i = 0
while $i < maxbuttons
  if buttonlist[$i].btimer != 0
    set $n = $n + 1
  end
  set $i = $i + 1
end
printf "LIMIT buttons %d (vanilla 16)\n", $n

# a hitscan along the diagonal, across the grid
call P_LineAttack(players[0].mo, 0x20000000, 0x8000000, 0, 0)
printf "LIMIT intercepts %d (vanilla 128)\n", intercept_p - intercepts

# a big thing (radius 48, like a mancubus) between pillars touches all
# their (scrolling) walls
set var $r = players[0].mo->radius
set var players[0].mo->radius = 48 << 16
call P_CheckPosition(players[0].mo, 968 << 16, 968 << 16)
printf "LIMIT spechit %d (vanilla 8)\n", numspechit
set var players[0].mo->radius = $r

# save the level with its 1600 extra thinkers: the savegame buffer is
# sized for the level (it was a fixed size, checked only after writing)
call G_SaveGame(0, "STRESS")
break M_WriteFile
continue
delete
printf "LIMIT saved %d bytes\n", length
up
printf "LIMIT save buffer %d bytes\n", savesize

# let the thinkers run, switches time out, frames render
continue
