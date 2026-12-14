NDK ?= ../UP-Term/vendor/ndk-3.2r4-Include_H
CFG ?= ../UP-Term/build/vbcc-aos68k.cfg
VTCON ?= ../UP-Term

SuperType: supertype.o dotmatrix.o picture.o follower.o rowfall.o overlay.o sprites.o rasterbars.o laser.o copperletters.o eat.o barrel.o wobble.o melt.o shatter.o vector.o cracktro.o reveal.o piccopper.o vtasm.o
	vlink -bamigahunk -x -Bstatic -Cvbcc -nostdlib -s -M -gc-all -e _entry -o $@ supertype.o dotmatrix.o picture.o follower.o rowfall.o overlay.o sprites.o rasterbars.o laser.o copperletters.o eat.o barrel.o wobble.o melt.o shatter.o vector.o cracktro.o reveal.o piccopper.o vtasm.o > $@.map
	@# no startup code: DOS jumps to the first byte, so a function body above entry() runs instead of the program
	@grep -q "0x00000000 _entry:" $@.map || { echo "SuperType: entry() is not the first function"; rm -f $@ $@.map; exit 1; }
	@rm -f $@.map

supertype.o: supertype.c dotmatrix.h rowfall.h picture.h follower.h sprites.h rasterbars.h copperletters.h eat.h cracktro.h reveal.h border.h vbcount.h fxstep.h rbband.h rtgpaint.h
	vc +$(CFG) -I$(NDK) -I$(VTCON)/handler -cpu=68000 -O2 -size -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ supertype.c

dotmatrix.o: dotmatrix.c dotmatrix.h rowfall.h barrel.h shatter.h vector.h reveal.h overlay.h ovgeo.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ dotmatrix.c

picture.o: picture.c picture.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ picture.c

sprites.o: sprites.c sprites.h dotmatrix.h vbcount.h rowfall.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ sprites.c

follower.o: follower.c follower.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ follower.c

# host self-check of the follower's picture search
vector.o: vector.c vector.h rowfall.h overlay.h ovgeo.h rasterbars.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ vector.c

vtasm.o: vtasm.s
	vasmm68k_mot -quiet -Fhunk -m68000 -nowarn=62 -o $@ vtasm.s

rowfall.o: rowfall.c rowfall.h overlay.h ovgeo.h copperletters.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ rowfall.c

wobble.o: wobble.c wobble.h overlay.h ovgeo.h copperletters.h rasterbars.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ wobble.c

shatter.o: shatter.c shatter.h rowfall.h overlay.h ovgeo.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ shatter.c

rasterbars.o: rasterbars.c rasterbars.h overlay.h ovgeo.h laser.h rowfall.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ rasterbars.c

laser.o: laser.c laser.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ laser.c

cracktro.o: cracktro.c cracktro.h rasterbars.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ cracktro.c

# host self-check of the scroller positions, star wrap, slide ease and message
cttest:
	cc -DCT_HOST -DRB_HOST -Wall -o tests/cttest tests/cttest.c && ./tests/cttest tests/ovtest

# host self-check of the RTG rainbow's wheel walk and ink test
rtgtest:
	cc -Wall -o tests/rtgtest tests/rtgtest.c && ./tests/rtgtest

# host self-check of the bar paths and shades
rbtest:
	cc -DRB_HOST -Wall -o tests/rbtest tests/rbtest.c && ./tests/rbtest

overlay.o: overlay.c overlay.h ovrun.h ovgeo.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ overlay.c

copperletters.o: copperletters.c copperletters.h overlay.h ovgeo.h laser.h rasterbars.h rowfall.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ copperletters.c

eat.o: eat.c eat.h overlay.h ovgeo.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ eat.c

barrel.o: barrel.c barrel.h overlay.h ovgeo.h copperletters.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ barrel.c

brtest:
	cc -DBR_HOST -Wall -o tests/brtest tests/brtest.c && ./tests/brtest

vttest:
	cc -DVT_HOST -DRB_HOST -Wall -o tests/vttest tests/vttest.c && ./tests/vttest

# vtasm.s against vector.c's C loops on an emulated 68000 (vamos)
vtasmtest: vtasm.o tests/vtasmtest.c vector.c
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -DRB_HOST -DVT_HOST -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -o tests/vtasmtest tests/vtasmtest.c vtasm.o && vamos -C 68000 tests/vtasmtest

# host self-check of which screens get the overlay plane
ovtest:
	cc -Wall -o tests/ovtest tests/ovtest.c && ./tests/ovtest

# host self-check: a slow machine skips effect steps and keeps the length (W245)
fxtest:
	cc -Wall -o tests/fxtest tests/fxtest.c && ./tests/fxtest

rbbandtest:
	cc -Wall -o tests/rbbandtest tests/rbbandtest.c && ./tests/rbbandtest

rftest:
	cc -DRF_HOST -Wall -o tests/rftest tests/rftest.c && ./tests/rftest

foltest:
	cc -Wall -o tests/foltest tests/foltest.c && ./tests/foltest

# host self-check of the ILBM reader and the picture text stream
pictest:
	cc -Wall -o tests/pictest tests/pictest.c && ./tests/pictest

# method S (W174): palette reduction and dither
pstest:
	cc -Wall -o tests/pstest tests/pstest.c && ./tests/pstest

# host self-check of BORDER=ON|OFF
bdtest:
	cc -Wall -o tests/bdtest tests/bdtest.c && ./tests/bdtest

# host self-check of the page layout
test:
	cc -DDM_HOST -Wall -o tests/dmtest tests/dmtest.c && ./tests/dmtest

reveal.o: reveal.c reveal.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ reveal.c

# host self-check: every REVEAL style ends with the screen plain output gives
revealtest:
	cc -Wall -o tests/revealtest tests/revealtest.c && ./tests/revealtest

clean:
	rm -f supertype.o dotmatrix.o picture.o follower.o rowfall.o overlay.o sprites.o rasterbars.o laser.o copperletters.o eat.o barrel.o wobble.o melt.o shatter.o vector.o cracktro.o reveal.o piccopper.o vtasm.o SuperType tests/revealtest tests/brtest tests/vttest tests/vtasmtest tests/rbtest tests/rtgtest tests/dmtest tests/rftest tests/pictest tests/foltest tests/sctest tests/cltest tests/eattest tests/wbtest tests/mttest tests/shtest tests/cttest tests/bdtest tests/srtest tests/pcptest tests/fxtest tests/rbbandtest

sctest:
	cc -DSC_HOST -Wall -o tests/sctest tests/sctest.c && ./tests/sctest

# host self-check of the Basic Screen Eat walk (every cell up to the cursor eaten once)
eattest:
	cc -DEAT_HOST -Wall -o tests/eattest tests/eattest.c && ./tests/eattest

shtest:
	cc -DSH_HOST -DRF_HOST -Wall -o tests/shtest tests/shtest.c && ./tests/shtest

# host self-check of the Copper Letters colour math
cltest:
	cc -Wall -o tests/cltest tests/cltest.c && ./tests/cltest

# host self-check of the Sine Wobble shift, row and colour math
wbtest:
	cc -Wall -o tests/wbtest tests/wbtest.c && ./tests/wbtest

# host self-check of the piccopper merge rule (fewest lines wins, base after, compare before store, 4 slots)
pcptest:
	cc -Wall -o tests/pcptest tests/pcptest.c && ./tests/pcptest

piccopper.o: piccopper.c piccopper.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ piccopper.c

melt.o: melt.c melt.h overlay.h ovgeo.h rowfall.h vbcount.h
	vc +$(CFG) -I$(NDK) -cpu=68000 -O2 -c99 -warn=-1 -dontwarn=79,163,166,167,168,170,306,307,81 -c -o $@ melt.c

mttest:
	cc -DMT_HOST -Wall -o tests/mttest tests/mttest.c && ./tests/mttest

# host self-check of the switch wiring: template, usage, enum and oldArgs tables agree (SHOWREEL last)
srtest:
	cc -Wall -o tests/srtest tests/srtest.c && ./tests/srtest
