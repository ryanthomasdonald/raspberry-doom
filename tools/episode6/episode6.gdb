# episode6.gdb - walk the episode-6 stand-in (standin6.py) on the Ultimate
# stand-in with SIGIL's (episode 5): rdoom -iwad ult.wad -file sig.wad
# ep6.wad -deh patch.deh -warp 6 1, RDOOM_UNCAPPED=0 (one frame per tic).
# Prints EP6 lines the regression check reads.
set pagination off
set confirm off

break G_Ticker if gametic == 30
run
delete
printf "EP6 episodes %d menu-items %d sixth \"%s\" picture \"%s\"\n", gameepisodes, EpiDef.numitems, epi_text[5], EpisodeMenu[5].name
printf "EP6 level E%dM%d title \"%s\" music %s\n", gameepisode, gamemap, w_title.l, mus_playing->name
printf "EP6 floor %.8s spider %d health %d\n", lumpinfo[firstflat + sectors[0].floorpic].name, mobjinfo[MT_SPIDER].spawnhealth, players[0].health
set $l = firstspritelump + sprites[SPR_CLIP].spriteframes[0].lump[0]
printf "EP6 clip sprite from the add-on %d, flats from both %d\n", lumpinfo[$l].handle != lumpinfo[W_GetNumForName("PLAYPAL")].handle, R_FlatNumForName("FLOOR4_8") != R_FlatNumForName("RDFLAT1")
printf "EP6 text \"%s\"\n", DEH_String("Picked up a clip.")
call G_DeferedInitNew(2, 6, 2)

break G_Ticker if gametic == 60
continue
delete
printf "EP6 E6M2 sidedefs>32767 %d vertices>32767 %d blockmap %dx%d title \"%s\"\n", numsides > 32767, numvertexes > 32767, bmapwidth, bmapheight, w_title.l
call G_DeferedInitNew(2, 6, 3)

break G_Ticker if gametic == 90
continue
delete
printf "EP6 E6M3 title \"%s\"\n", w_title.l
call G_SecretExitLevel()

break G_Ticker if gametic == 120
continue
delete
printf "EP6 secret exit E6M3 -> E6M%d, par %d s, pictures %s %s\n", wminfo.next + 1, wminfo.partime / 35, wminfo.lastpic, wminfo.nextpic
call G_DeferedInitNew(2, 6, 9)

break G_Ticker if gametic == 150
continue
delete
call G_ExitLevel()

break G_Ticker if gametic == 160
continue
delete
printf "EP6 exit E6M9 -> E6M%d\n", wminfo.next + 1
call G_DeferedInitNew(2, 6, 8)

break G_Ticker if gametic == 190
continue
delete
call G_ExitLevel()

break G_Ticker if gametic == 210
continue
delete
printf "EP6 after E6M8: gamestate %d nonext %d\n", gamestate, wminfo.nonext
call G_WorldDone()

break G_Ticker if gametic == 230
continue
delete
printf "EP6 finale: gamestate %d text \"%s\"\n", gamestate, finaletext
call G_DeferedInitNew(2, 1, 1)

break G_Ticker if gametic == 260
continue
delete
printf "EP6 back in E1M1: spider %d title \"%s\"\n", mobjinfo[MT_SPIDER].spawnhealth, w_title.l
kill
quit
