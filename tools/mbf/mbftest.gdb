# mbftest.gdb - what the engine made of tools/mbf/mbftest.py's add-on:
# rdoom -file mbftest.wad -warp 1 1 (RDOOM_UNCAPPED=0). Prints MBF lines
# the regression check reads.
set pagination off
set confirm off

break G_Ticker if gametic == 70
run
delete
printf "MBF rules mbf %d mbf21 %d complevel %d\n", mbf_features, mbf21, compatibility_level
printf "MBF tables states %d things %d sprites %d sounds %d\n", num_states >= 1105, num_mobj_types >= 154, num_sprites > 500, num_sfx > 600
printf "MBF names sprite500 %s sound600 %s fre000 %s\n", sprnames[500], S_sfx[600].name, S_sfx[500].name
printf "MBF imp flags2 %d infight %d proj %d fast %d zombie drops %d\n", mobjinfo[MT_TROOP].flags2, mobjinfo[MT_TROOP].infighting_group, mobjinfo[MT_TROOP].projectile_group, mobjinfo[MT_TROOP].altspeed, mobjinfo[MT_POSSESSED].droppeditem
printf "MBF args %d %d %d %d %d flags %d spawnobject %d\n", states[1104].args[0], states[1104].args[1], states[1104].args[2], states[1104].args[3], states[1104].args[4], states[1104].flags, states[1100].args[0]
printf "MBF pistol flags %d per shot %d enabled %d\n", weaponinfo[1].flags, weaponinfo[1].ammopershot, weaponinfo[1].intflags
set $th = thinkercap.next
set $markers = 0
set $markerspr = -1
set $friendtarget = -2
set $friendflag = 0
while $th != &thinkercap
  if $th->function.acp1 == (actionf_p1) P_MobjThinker
    set $mo = (mobj_t *) $th
    if $mo->type == 152
      set $markers = $markers + 1
      set $markerspr = $mo->sprite
    end
    if $mo->type == MT_TROOP
      set $friendflag = ($mo->flags & MF_FRIEND) != 0
      if $mo->target
        set $friendtarget = $mo->target->type
      else
        set $friendtarget = -1
      end
    end
  end
  set $th = $th->next
end
printf "MBF markers %d sprite %d friend %d targets %d (zombieman %d)\n", $markers, $markerspr, $friendflag, $friendtarget, MT_POSSESSED
printf "MBF kills total %d\n", totalkills
kill
quit
