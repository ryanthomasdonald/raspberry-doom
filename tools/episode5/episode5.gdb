# episode5.gdb - walk SIGIL's episode 5 with the stand-ins (standin.py):
# rdoom -iwad ultimate.wad -file sigil.wad -warp 5 1, RDOOM_UNCAPPED=0 (one
# frame per tic) and RDOOM_FAKE_* set to capture frames. Prints EP5 lines
# the regression check reads; frames show the menu, an intermission and
# the ending.
set pagination off
set confirm off

break G_Ticker if gametic == 30
run
delete
printf "EP5 episodes %d menu-items %d\n", gameepisodes, EpiDef.numitems
printf "EP5 level E%dM%d name \"%s\"\n", gameepisode, gamemap, mapnames[(gameepisode-1)*9+gamemap-1]
printf "EP5 sky %.8s music d_%s\n", textures[skytexture]->name, mus_playing->name
# DOOM's own episode menu, on the fifth entry
call M_StartControlPanel()
call M_SetupNextMenu(&EpiDef)
set var itemOn = 4

break G_Ticker if gametic == 70
continue
delete
call M_ClearMenus()
call G_DeferedInitNew(2, 5, 6)

break G_Ticker if gametic == 100
continue
delete
printf "EP5 level E%dM%d music d_%s\n", gameepisode, gamemap, mus_playing->name
call G_SecretExitLevel()

break G_Ticker if gametic == 130
continue
delete
printf "EP5 secret exit from E5M6 -> E5M%d (want 9), par %d s\n", wminfo.next + 1, wminfo.partime / 35
call G_DeferedInitNew(2, 5, 9)

break G_Ticker if gametic == 160
continue
delete
call G_ExitLevel()

break G_Ticker if gametic == 170
continue
delete
printf "EP5 exit from E5M9 -> E5M%d (want 7)\n", wminfo.next + 1
call G_DeferedInitNew(2, 5, 8)

break G_Ticker if gametic == 200
continue
delete
call G_ExitLevel()

break G_Ticker if gametic == 230
continue
delete
printf "EP5 after E5M8: gamestate %d (2 = finale), text \"%.24s\"\n", gamestate, finaletext

continue
