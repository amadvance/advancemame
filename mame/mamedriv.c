// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, MAME Team
/*
 * The list of all available drivers. Drivers have to be included here to be
 * recognized by the executable.
 *
 * To save some typing, we use a hack here. This file is recursively #included
 * twice, with different definitions of the DRIVER() macro. The first one
 * declares external references to the drivers; the second one builds an array
 * storing all the drivers.
 */

#include "driver.h"

#ifndef DRIVER_RECURSIVE

#define DRIVER_RECURSIVE

/* step 1: declare all external references */
#define DRIVER(NAME) extern game_driver driver_##NAME;
#include "mamedriv.c"

/* step 2: define the drivers[] array */
#undef DRIVER
#define DRIVER(NAME) &driver_##NAME,
const game_driver * const drivers[] =
{
#include "mamedriv.c"
	0	/* end of array */
};

#else	/* DRIVER_RECURSIVE */

	/* "Pacman hardware" games */
	DRIVER( puckman )	/* (c) 1980 Namco */
	DRIVER( puckmanb )	/* (c) 1980 Namco */
	DRIVER( puckmana )	/* (c) 1980 Namco */
	DRIVER( puckmanf )	/* hack */
	DRIVER( puckmanh )	/* hack */
	DRIVER( pacman )	/* (c) 1980 Midway */
	DRIVER( pacmanf )	/* hack */
	DRIVER( puckmod )	/* (c) 1981 Namco */
	DRIVER( pacmod )	/* (c) 1981 Midway */
	DRIVER( newpuc2 )	/* hack */
	DRIVER( newpuc2b )	/* hack */
	DRIVER( newpuckx )	/* hack */
	DRIVER( pacheart )	/* hack */
	DRIVER( hangly )	/* hack */
	DRIVER( hangly2 )	/* hack */
	DRIVER( hangly3 )	/* hack */
	DRIVER( piranhah )	/* hack */
	DRIVER( abscam )	/* hack */
	DRIVER( crush )		/* (c) 1981 Kural Samno Electric Ltd */
	DRIVER( crush2 )	/* (c) 1981 Kural Esco Electric Ltd - bootleg? */
	DRIVER( crush4 )	/* Kural Electric Ltd - bootleg? */
	DRIVER( crush5 )	/* Kural TWT */
	DRIVER( maketrax )	/* (c) 1981 Williams, high score table says KRL (fur Kural) */
	DRIVER( maketrxb )	/* (c) 1981 [Kural] (Williams license) */
	DRIVER( korosuke )	/* (c) 1981 Kural Electric */
	DRIVER( mbrush )	/* 1981 bootleg */
	DRIVER( paintrlr )	/* 1981 bootleg */
	DRIVER( pacplus )
	DRIVER( joyman )	/* hack */
	DRIVER( ctrpllrp )	/* hack */
	DRIVER( eyes )		/* (c) 1982 Digitrex Techstar + "Rockola presents" */
	DRIVER( eyes2 )		/* (c) 1982 Techstar + "Rockola presents" */
	DRIVER( eyeszacb )	/* (c) 1982 Zaccaria / bootleg */
	DRIVER( mrtnt )		/* (c) 1983 Telko */
	DRIVER( gorkans )	/* (c) 1984 Techstar */
	DRIVER( cannonbp )	/* (c) 1985 Novomatic */
	DRIVER( eggor )		/* (c) 1983 Telko */
	DRIVER( jumpshot )	/* (c) 1985 Bally Midway */
	DRIVER( jumpshotp )	/* (c) 1985 Bally Midway */
	DRIVER( shootbul )	/* (c) 1985 Bally Midway */
	DRIVER( piranha )	/* GL */
	DRIVER( piranhao )	/* GL */
	DRIVER( nmouse )	/* (c) 1981 Amenip (Palcom Queen River) */
	DRIVER( nmouseb )	/* (c) 1981 Amenip Nova Games Ltd. */
	DRIVER( mspacman )	/* (c) 1981 Midway */ /* made by Gencomp */
	DRIVER( mspacmnf )	/* hack */
	DRIVER( mspacmat )	/* hack */
	DRIVER( mspactwin )	/* hack */
	DRIVER( woodpeck )
	DRIVER( woodpeca )
	DRIVER( mspacmab )	/* bootleg */
	DRIVER( mspacmbe )	/* bootleg */
	DRIVER( pacgal )	/* hack */
	DRIVER( mspacpls )	/* hack */
	DRIVER( ponpoko )	/* (c) 1982 Sigma Ent. Inc. */
	DRIVER( ponpokov )	/* (c) 1982 Sigma Ent. Inc. + Venture Line license */
	DRIVER( lizwiz )	/* (c) 1985 Techstar + "Sunn presents" */
	DRIVER( alibaba )	/* (c) 1982 Sega */
	DRIVER( alibabab )	/* bootleg */
	DRIVER( dremshpr )	/* (c) 1982 Sanritsu */
	DRIVER( vanvan )	/* (c) 1983 Sanritsu */
	DRIVER( vanvank )	/* (c) 1983 Karateco (bootleg?) */
	DRIVER( vanvanb )	/* (c) 1983 Karateco (bootleg?) */
	DRIVER( bwcasino )	/* (c) 1983 Epos Coropration */
	DRIVER( acitya )	/* (c) 1983 Epos Corporation */
	DRIVER( theglobp )	/* (c) 1983 Epos Corporation */
	DRIVER( sprglobp )	/* (c) 1983 Epos Corporation */
	DRIVER( sprglbpg )	/* German bootleg */
	DRIVER( beastfp )	/* (c) 1984 Epos Corporation */
	DRIVER( rocktrv2 )	/* (c) 1986 Triumph Software Inc */
	DRIVER( bigbucks )	/* (c) 1986 Dynasoft Inc. */
	DRIVER( mschamps )	/* hack */

	DRIVER( pactetris )
	DRIVER( pollen )
	DRIVER( dilith )
	DRIVER( ghohunt )
	DRIVER( pacupacu )
	DRIVER( pakupaku )
	DRIVER( chuckie )

	/* S2650 Pacman Kits */
	DRIVER( drivfrcp )	/* (c) 1984 Shinkai Inc. (Magic Eletronics Inc. licence) */
	DRIVER( 8bpm )		/* (c) 1985 Seatongrove Ltd (Magic Eletronics USA licence) */
	DRIVER( clubpacm )
	DRIVER( birdiy )
	DRIVER( porky )		/* (c) 1985 Shinkai Inc. (Magic Eletronics Inc. licence) */
	DRIVER( numcrash )

	DRIVER( pengo )		/* 834-0386 (c) 1982 Sega */
	DRIVER( pengoja )	/* 834-0386 (c) 1982 Sega */
	DRIVER( pengoa )	/* 834-0386 (c) 1982 Sega */
	DRIVER( pengoj )	/* 834-0386 (c) 1982 Sega */
	DRIVER( pengoc )	/* 834-0386 (c) 1982 Sega */
	DRIVER( pengob )	/* Sega 315-5010 */
	DRIVER( pengojbl )	/* bootleg */
	DRIVER( penta )		/* bootleg */
	DRIVER( jrpacmbl )	/* bootleg on Pengo HW */

	DRIVER( jrpacman )	/* (c) 1983 Midway */

	/* Epos games */
	DRIVER( megadon )	/* (c) 1982 */
	DRIVER( catapult )	/* (c) 1982 */
        DRIVER( eeekk )		/* (c) 1983 */
	DRIVER( suprglob )	/* (c) 1983 */
	DRIVER( theglob )	/* (c) 1983 */
	DRIVER( theglob2 )	/* (c) 1983 */
	DRIVER( theglob3 )	/* (c) 1983 */
	DRIVER( igmo )		/* (c) 1984 */
	DRIVER( dealer )	/* (c) 198? */
	DRIVER( revngr84 )
	DRIVER( revenger )	/* (c) 1984 */

	/* "Galaxian hardware" games */
	DRIVER( bmxstunts )
	DRIVER( victoryc )
	DRIVER( fantastc )
	DRIVER( monsterz )
	DRIVER( namenayo )
	DRIVER( sbhoei )
	DRIVER( 119 )
	DRIVER( galaxian )	/* (c) Namco */
	DRIVER( galaxiana )	/* (c) Namco */
	DRIVER( galaxianm )	/* (c) Midway */
	DRIVER( galaxianmo )	/* (c) Midway */
	DRIVER( superg )	/* hack */
	DRIVER( galapx )	/* hack */
	DRIVER( moonaln )	/* [Nichibutsu] (Karateco license) or hack */
	DRIVER( galap1 )	/* hack */
	DRIVER( galap4 )	/* hack */
	DRIVER( galturbo )	/* hack */
	DRIVER( swarm )		/* hack */
	DRIVER( zerotime )	/* hack */
	DRIVER( starfght )	/* hack */
	DRIVER( tst_galx )
	DRIVER( pandajump )
	DRIVER( pandajump2 )
	DRIVER( gmgalax )	/* bootleg */
	DRIVER( pisces )	/* Subelectro */
	DRIVER( piscesb )	/* bootleg */
	DRIVER( omni )		/* bootleg */
	DRIVER( uniwars )	/* (c) Irem */
	DRIVER( gteikoku )	/* (c) Irem */
	DRIVER( gteikokub )	/* bootleg */
	DRIVER( gteikokub2 )	/* bootleg */
	DRIVER( spacbat2 )	/* bootleg */
	DRIVER( skyraidr )	/* bootleg */
	DRIVER( batman2 )	/* bootleg */
	DRIVER( warofbug )	/* (c) 1981 Armenia */
	DRIVER( redufo )	/* bootleg - original should be (c) Artic */
	DRIVER( redufob )	/* bootleg - original should be (c) Artic */
	DRIVER( exodus )	/* Subelectro - bootleg? */
	DRIVER( streakng )	/* [1980] Shoei */
	DRIVER( pacmanbl )	/* bootleg */
	DRIVER( devilfshgb )	/* (c) 1984 Vision / Artic (bootleg?) */
	DRIVER( zigzagb )	/* (c) 1982 LAX */
	DRIVER( zigzagb2 )	/* (c) 1982 LAX */
	DRIVER( jumpbug )	/* (c) 1981 Rock-ola */
	DRIVER( jumpbugb )	/* (c) 1981 Sega */
	DRIVER( levers )	/* (c) 1983 Rock-ola */
	DRIVER( azurian )	/* (c) 1982 Rait Electronics Ltd */
	DRIVER( orbitron )	/* Signatron USA */
	DRIVER( mooncrgx )	/* bootleg */
	DRIVER( mooncrst )	/* (c) 1980 Nichibutsu */
	DRIVER( mooncrstuu )	/* (c) 1980 Nichibutsu USA */
	DRIVER( mooncrsto )	/* (c) 1980 Nichibutsu */
	DRIVER( mooncrstg )	/* (c) 1980 Gremlin */
	DRIVER( smooncrs )	/* Gremlin */
	DRIVER( mooncrsb )	/* bootleg */
	DRIVER( mooncrs2 )	/* bootleg */
	DRIVER( mooncrs3 )	/* bootleg */
	DRIVER( fantazia )	/* bootleg */
	DRIVER( moonqsr )	/* (c) 1980 Nichibutsu */
	DRIVER( mshuttle )	/* (c) 1981 Nichibutsu */
	DRIVER( mshuttlej )	/* (c) 1981 Nichibutsu */
	DRIVER( mshuttlej2 )	/* (c) 1981 Nichibutsu */
	DRIVER( moonal2 )	/* Nichibutsu */
	DRIVER( moonal2b )	/* Nichibutsu */
	DRIVER( supergx )	/* ? */
	DRIVER( eagle )		/* (c) Centuri */
	DRIVER( eagle2 )	/* (c) Centuri */
	DRIVER( eagle3 )	/* (c) Centuri */
	DRIVER( spctbird )	/* (c) Fortrek */
	DRIVER( skybase )	/* (c) 1982 Omori Electric Co., Ltd. */
	DRIVER( checkman )	/* (c) 1982 Zilec-Zenitone */
	DRIVER( checkmanj )	/* (c) 1982 Jaleco (Zenitone/Zilec in ROM CM4, and the programmer names) */
	DRIVER( dingo )		/* (c) 1983 Ashby Computers and Graphics LTD. + Jaleco license */
	DRIVER( dingoe )	/* (c) 1983 Ashby Computers and Graphics LTD. + Jaleco license */
	DRIVER( blkhole )	/* TDS (Tokyo Denshi Sekkei) */
	DRIVER( kingball )	/* (c) 1980 Namco */
	DRIVER( kingballj )	/* (c) 1980 Namco */
	DRIVER( scorpionmc )	/* bootleg */
	DRIVER( frogg )		/* bootleg */
	DRIVER( 4funin1 )		/* (c) 1981 Armenia / Food and Fun */
	DRIVER( bagmanmc )	/* bootleg */
	DRIVER( dkongjrm )	/* bootleg */
	DRIVER( ozon1 )		/* (c) 1983 Proma */
	DRIVER( ladybugg )	/* bootleg */
	DRIVER( vpool )		/* bootleg */
	DRIVER( drivfrcg )	/* Shinkai */
	DRIVER( drivfrcb )	/* bootleg */
	DRIVER( bongo )		/* Jetsoft */
	DRIVER( hunchbkg )	/* Century */
	DRIVER( harem )		/* I.G.R. */
	DRIVER( tazzmang )
	DRIVER( racknrol )	/* Status (Senko Kit) */
	DRIVER( hexpool )	/* Status (Senko Kit) */
	DRIVER( trvchlng )	/* Senko */

	/* Has some similarities with Moon Cresta but Board is very different */
	DRIVER( rockclim )	/* (c)1981 Taito */

	/* "Scramble hardware" (and variations) games */
	DRIVER( scramble )	/* GX387 (c) 1981 Konami */
	DRIVER( scrambles )	/* GX387 (c) 1981 Stern */
	DRIVER( scramblb )	/* bootleg */
	DRIVER( explorer )	/* bootleg */
	DRIVER( strfbomb )	/* bootleg */
	DRIVER( staratk )	/* (c) 1981 Hiraoka New York */
	DRIVER( atlantis )	/* (c) 1981 Comsoft */
	DRIVER( atlantis2 )	/* (c) 1981 Comsoft */
	DRIVER( theend )	/* (c) 1980 Konami */
	DRIVER( theends )	/* (c) 1980 Stern */
	DRIVER( omegab )		/* bootleg */
	DRIVER( ckongs )	/* bootleg */
	DRIVER( froggers )	/* bootleg */
	DRIVER( frogf )		/* bootleg */
	DRIVER( amidars )	/* GX337 (c) 1982 Konami */
	DRIVER( triplep )	/* (c) 1982 KKI */	/* made by Sanritsu? */
	DRIVER( knockout )	/* (c) 1982 KKK */
	DRIVER( mariner )	/* (c) 1981 Amenip */
	DRIVER( 800fath )	/* (c) 1981 Amenip + U.S. Billiards license */
	DRIVER( mars )		/* (c) 1981 Artic */
	DRIVER( devilfsh )	/* (c) 1982 Artic */
	DRIVER( newsin7 )	/* (c) 1983 ATW USA, Inc. */
	DRIVER( mrkougar )	/* (c) 1984 ATW */
	DRIVER( mrkougar2 )
	DRIVER( mrkougb )	/* bootleg */
	DRIVER( mrkougb2 )	/* bootleg */
	DRIVER( hotshock )	/* (c) 1982 E.G. Felaco */
	DRIVER( hotshockb )
	DRIVER( conquer )	/* (c) 1982 ???? */
	DRIVER( hunchbks )	/* (c) 1983 Century */
	DRIVER( hncholms )
	DRIVER( cavelon )	/* (c) 1983 Jetsoft */
	DRIVER( sfx )		/* (c) 1983 Nichibutsu */
	DRIVER( skelagon )	/* (c) 1983 Nichibutsu USA */
	DRIVER( mimonscr )
	DRIVER( mimonkey )
	DRIVER( mimonsco )
	DRIVER( scobra )	/* GX316 (c) 1981 Konami */
	DRIVER( scobras )	/* GX316 (c) 1981 Stern */
	DRIVER( scobrase )	/* GX316 (c) 1981 Stern */
	DRIVER( scobrab )	/* GX316 (c) 1981 Karateco (bootleg?) */
	DRIVER( stratgyx )	/* GX306 (c) 1981 Konami */
	DRIVER( stratgys )	/* GX306 (c) 1981 Stern */
	DRIVER( armorcar )	/* (c) 1981 Stern */
	DRIVER( armorcar2 )	/* (c) 1981 Stern */
	DRIVER( moonwar )	/* (c) 1981 Stern */
	DRIVER( moonwara )	/* (c) 1981 Stern */
	DRIVER( spdcoin )	/* (c) 1984 Stern */
	DRIVER( darkplnt )	/* (c) 1982 Stern */
	DRIVER( tazmania )	/* (c) 1982 Stern */
	DRIVER( tazmani2 )	/* (c) 1982 Stern */
	DRIVER( calipso )	/* (c) 1982 Tago */
	DRIVER( anteater )	/* (c) 1982 Tago */
	DRIVER( anteaterg )	/* (c) ? */
	DRIVER( anteateruk )	/* (c) ? */
	DRIVER( rescue )	/* (c) 1982 Stern */
	DRIVER( aponow )	/* bootleg */
	DRIVER( minefld )	/* (c) 1983 Stern */
	DRIVER( losttomb )	/* (c) 1982 Stern */
	DRIVER( losttombh )	/* (c) 1982 Stern */
	DRIVER( superbon )	/* bootleg */
	DRIVER( hustler )	/* GX343 (c) 1981 Konami */
	DRIVER( billiard )	/* bootleg */
	DRIVER( hustlerb )	/* bootleg */
	DRIVER( frogger )	/* GX392 (c) 1981 Konami */
	DRIVER( froggers1 )	/* (c) 1981 Sega */
	DRIVER( froggers2 )	/* 834-0068 (c) 1981 Sega */
	DRIVER( froggermc )	/* 800-3110 (c) 1981 Sega */
	DRIVER( amidar )	/* GX337 (c) 1981 Konami */
	DRIVER( amidar1 )	/* GX337 (c) 1981 Konami */
	DRIVER( amidaru )	/* GX337 (c) 1982 Konami + Stern license */
	DRIVER( amidaro )	/* GX337 (c) 1982 Konami + Olympia license */
	DRIVER( amidarb )	/* bootleg */
	DRIVER( amigo )		/* bootleg */
	DRIVER( turtles )	/* (c) 1981 Stern */
	DRIVER( turpin )	/* (c) 1981 Sega */
	DRIVER( 600 )		/* GX353 (c) 1981 Konami */
	DRIVER( flyboy )	/* (c) 1982 Kaneko */
	DRIVER( flyboyb )	/* bootleg */
	DRIVER( fastfred )	/* 136009   (c) 1982 Atari */
	DRIVER( jumpcoas )	/* (c) 1983 Kaneko */
	DRIVER( jumpcoasa )	/* (c) 1983 Kaneko */
	DRIVER( jumpcoast )	/* (c) 1983 Taito */
	DRIVER( boggy84 )	/* bootleg, original is (c)1983 Taito/Kaneko */
	DRIVER( boggy84b )	/* bootleg, original is (c)1983 Taito/Kaneko */
	DRIVER( redrobin )	/* (c) 1986 Elettronolo */
	DRIVER( imago )
	DRIVER( imagoa )
	DRIVER( scorpion )	/* (c) 1982 Zaccaria */
	DRIVER( scorpiona )	/* (c) 1982 Zaccaria */
	DRIVER( ad2083 )	/* (c) 1983 Midcoin */

	/* "Crazy Climber hardware" games */
	DRIVER( cclimber )	/* (c) 1980 Nichibutsu */
	DRIVER( cclimberj )	/* (c) 1980 Nichibutsu */
	DRIVER( ccboot )	/* bootleg */
	DRIVER( ccboot2 )	/* bootleg */
	DRIVER( ckong )		/* (c) 1981 Kyoei / Falcon */
	DRIVER( ckongo )	/* bootleg */
	DRIVER( ckongalc )	/* bootleg */
	DRIVER( bigkong )	/* bootleg */
	DRIVER( monkeyd )	/* bootleg */
	DRIVER( ckongpt2 )	/* (c) 1981 Falcon */
	DRIVER( ckongpt2a )	/* (c) 1981 Falcon */
	DRIVER( ckongpt2jeu )	/* bootleg */
	DRIVER( ckongpt2b )	/* bootleg */
	DRIVER( rpatrol )	/* bootleg */
	DRIVER( rpatrolb )	/* bootleg */
	DRIVER( silvland )	/* Falcon */
	DRIVER( yamato )	/* (c) 1983 Sega */
	DRIVER( yamatoa )	/* (c) 1983 Sega */
	DRIVER( yamatou )	/* (c) 1983 Sega */
	DRIVER( toprollr )	/* (c) 1983 Jaleco */
	DRIVER( swimmer )	/* (c) 1982 Tehkan */
	DRIVER( swimmera )	/* (c) 1982 Tehkan */
	DRIVER( swimmerb )	/* (c) 1982 Tehkan */
	DRIVER( au )
	DRIVER( tangramq )
	DRIVER( guzzler )	/* (c) 1983 Tehkan */
	DRIVER( cannonb )	/* (c) 1985 Soft */
	DRIVER( cannonb2 )	/* (c) 1985 TV Game Gruenberg */

	/* Nichibutsu games */
	DRIVER( gomoku )	/* (c) 1981 */
	DRIVER( wiping )	/* (c) 1982 */
	DRIVER( rugrats )	/* (c) 1983 */
	DRIVER( dacholer )	/* (c) 1983 */
	DRIVER( itaten )
	DRIVER( kickboy )	/* (c) 1983 */
	DRIVER( friskyt )	/* (c) 1981 */
	DRIVER( friskyta )	/* (c) 1981 */
	DRIVER( radrad )	/* (c) 1982 Nichibutsu USA */
	DRIVER( seicross )	/* (c) 1984 + Alice */
	DRIVER( sectrzona )	/* (c) 1984 + Alice */
	DRIVER( firebatl )	/* (c) 1984 Taito */
	DRIVER( clshroad )	/* (c) 1986 Woodplace Inc. */
	DRIVER( clshroads )	/* (c) 1986 Status Games */
	DRIVER( tubep )		/* (c) 1984 + Fujitek */
	DRIVER( rjammer )	/* (c) 1984 + Alice */
	DRIVER( magmax )	/* (c) 1985 */
	DRIVER( cop01 )		/* (c) 1985 */
	DRIVER( cop01a )	/* (c) 1985 */
	DRIVER( mightguy )	/* (c) 1986 */
	DRIVER( terracre )	/* (c) 1985 */
	DRIVER( terracreo )	/* (c) 1985 */
	DRIVER( terracrea )	/* (c) 1985 */
	DRIVER( terracren )	/* (c) 1985 */
	DRIVER( amazon )	/* (c) 1986 */
	DRIVER( amatelas )	/* (c) 1986 */
	DRIVER( horekid )	/* (c) 1987 */
	DRIVER( horekidb )	/* bootleg */
	DRIVER( galivan )	/* (c) 1985 */
	DRIVER( galivan2 )	/* (c) 1985 */
	DRIVER( galivan3 )	/* (c) 1985 */
	DRIVER( dangar )	/* (c) 1986 */
	DRIVER( dangara )	/* (c) 1986 */
	DRIVER( dangarb )	/* (c) 1986 */
	DRIVER( dangarbt )	/* bootleg */
	DRIVER( ninjemak )	/* (c) 1986 (US?) */
	DRIVER( youma )		/* (c) 1986 (Japan) */
	DRIVER( legion )	/* (c) 1986 */
	DRIVER( legionjb )	/* (c) 1986 */
	DRIVER( terraf )	/* (c) 1987 */
	DRIVER( terrafb )	/* (c) 1987 */
	DRIVER( terrafu )	/* (c) 1987 Nichibutsu USA */
	DRIVER( kozure )	/* (c) 1987 (Japan) */
	DRIVER( armedf )	/* (c) 1988 */
	DRIVER( armedff )	/* (c) 1988 */
	DRIVER( cclimbr2 )	/* (c) 1988 (Japan) */
	DRIVER( cclimbr2a )	/* (c) 1988 (Japan) */
	DRIVER( skyrobo )
	DRIVER( bigfghtr )	/* (c) 1989 */

	/* Nichibutsu Mahjong games */
	DRIVER( hyhoo )		/* (c) 1987 */
	DRIVER( hyhoo2 )	/* (c) 1987 */

	DRIVER( pastelg )	/* (c) 1985 */

	DRIVER( bikkuri )
	DRIVER( crystalg )	/* (c) 1986 */
	DRIVER( crystal2 )	/* (c) 1986 */
	DRIVER( nightlov )	/* (c) 1986 */
	DRIVER( citylove )	/* (c) 1986 */
	DRIVER( mcitylov )	/* (c) 1986 */
	DRIVER( apparel )	/* (c) 1986 Central Denshi */
	DRIVER( secolove )	/* (c) 1986 */
	DRIVER( housemnq )	/* (c) 1987 */
	DRIVER( housemn2 )	/* (c) 1987 */
	DRIVER( livegal )	/* (c) 1987 */
	DRIVER( seiha )		/* (c) 1987 */
	DRIVER( seiham )	/* (c) 1987 */
	DRIVER( bijokkoy )	/* (c) 1987 */
	DRIVER( iemoto )	/* (c) 1987 */
	DRIVER( iemotom )	/* (c) 1987 */
	DRIVER( ryuuha )	/* (c) 1987 */
	DRIVER( ojousan )	/* (c) 1987 */
	DRIVER( ojousanm )	/* (c) 1987 */
	DRIVER( bijokkog )	/* (c) 1988 */
	DRIVER( orangec )	/* (c) 1988 Daiichi Denshi */
	DRIVER( orangeci )	/* (c) 1988 Daiichi Denshi */
	DRIVER( vipclub )	/* (c) 1988 Daiichi Denshi */
	DRIVER( korinai )	/* (c) 1988 */
	DRIVER( korinaim )	/* (c) 1988 */
	DRIVER( kaguya )	/* (c) 1988 MIKI SYOUJI */
	DRIVER( kaguya2 )	/* (c) 1989 MIKI SYOUJI */
	DRIVER( kaguya2f )	/* (c) 1989 MIKI SYOUJI */
	DRIVER( otonano )	/* (c) 1988 Apple */
	DRIVER( kanatuen )	/* (c) 1988 Panac */
	DRIVER( kyuhito )	/* (c) 1988 ROLLER TRON */
	DRIVER( mjsikaku )	/* (c) 1988 */
	DRIVER( mjsikakb )	/* (c) 1988 */
	DRIVER( mjsikakc )	/* (c) 1988 */
	DRIVER( mjsikakd )	/* (c) 1988 */
	DRIVER( mmsikaku )	/* (c) 1988 */
	DRIVER( mjcamerao )	/* (c) 1988 MIKI SYOUJI */

	DRIVER( msjiken )	/* (c) 1988 */
	DRIVER( hanamomo )	/* (c) 1988 */
	DRIVER( hanamomb )	/* (c) 1988 */
	DRIVER( telmahjn )	/* (c) 1988 */
	DRIVER( taiwanmb )	/* (c) 1988 */
	DRIVER( gionbana )	/* (c) 1989 */
	DRIVER( idhimitu )	/* (c) 1989 Digital Soft */
	DRIVER( mgion )		/* (c) 1989 */
	DRIVER( mjcamera )	/* (c) 1989 MIKI SYOUJI */
	DRIVER( mjcameram )	/* (c) 1989 MIKI SYOUJI */
	DRIVER( omotesnd )	/* (c) 1989 */
	DRIVER( abunai )	/* (c) 1989 */
	DRIVER( mjfocus )	/* (c) 1989 */
	DRIVER( mjfocusm )	/* (c) 1989 */
	DRIVER( peepshow )	/* (c) 1989 AC */
	DRIVER( scandal )	/* (c) 1989 */
	DRIVER( scandalm )	/* (c) 1989 */
	DRIVER( mgmen89 )	/* (c) 1989 */
	DRIVER( mjnanpas )	/* (c) 1989 BROOKS */
	DRIVER( mjnanpaa )	/* (c) 1989 BROOKS */
	DRIVER( mjnanpau )	/* (c) 1989 BROOKS */
	DRIVER( pairsnb )	/* (c) 1989 */
	DRIVER( pairsten )	/* (c) 1989 System Ten */
	DRIVER( ohpaipee )	/* (c) 1989 */
	DRIVER( togenkyo )	/* (c) 1989 */
	DRIVER( bananadr )	/* (c) 1989 DIGITAL SOFT */
	DRIVER( mladyhtr )	/* (c) 1990 */
	DRIVER( chinmoku )	/* (c) 1990 */
	DRIVER( maiko )		/* (c) 1990 */
	DRIVER( mmaiko )	/* (c) 1990 */
	DRIVER( club90s )	/* (c) 1990 */
	DRIVER( club90sa )	/* (c) 1990 */
	DRIVER( lovehous )	/* (c) 1990 */
	DRIVER( hanaoji )	/* (c) 1991 */

	DRIVER( pstadium )	/* (c) 1990 */
	DRIVER( triplew1 )	/* (c) 1989 */
	DRIVER( triplew2 )	/* (c) 1990 */
	DRIVER( ntopstar )	/* (c) 1990 */
	DRIVER( mjlstory )	/* (c) 1991 */
	DRIVER( vanilla )	/* (c) 1991 */
	DRIVER( finalbny )	/* (c) 1991 */
	DRIVER( qmhayaku )	/* (c) 1991 */
	DRIVER( mjgottub )	/* (c) 1991 */
	DRIVER( galkoku )	/* (c) 1989 Nichibutsu/T.R.TEC */
	DRIVER( hyouban )	/* (c) 1989 Nichibutsu/T.R.TEC */
	DRIVER( galkaika )	/* (c) 1989 Nichibutsu/T.R.TEC */
	DRIVER( tokyogal )	/* (c) 1989 */
	DRIVER( tokimbsj )	/* (c) 1989 */
	DRIVER( mcontest )	/* (c) 1989 */
	DRIVER( uchuuai )	/* (c) 1989 */
	DRIVER( av2mj1bb )	/* (c) 1991 MIKI SYOUJI/AV JAPAN */
	DRIVER( av2mj2rg )	/* (c) 1991 MIKI SYOUJI/AV JAPAN */

	DRIVER( mjuraden )	/* (c) 1992 Nichibutsu/Yubis */
	DRIVER( koinomp )	/* (c) 1992 */
	DRIVER( patimono )	/* (c) 1992 */
	DRIVER( janbari )	/* (c) 1992 Nichibutsu/Yubis/AV JAPAN */
	DRIVER( mjanbari )	/* (c) 1992 Nichibutsu/Yubis/AV JAPAN */
	DRIVER( ultramhm )	/* (c) 1993 Apple */
	DRIVER( gal10ren )	/* (c) 1993 FUJIC */
	DRIVER( renaiclb )	/* (c) 1993 FUJIC */
	DRIVER( mjlaman )	/* (c) 1993 Nichibutsu/AV JAPAN */
	DRIVER( mkeibaou )	/* (c) 1993 */
	DRIVER( pachiten )	/* (c) 1993 Nichibutsu/MIKI SYOUJI/AV JAPAN */
	DRIVER( sailorws )	/* (c) 1993 */
	DRIVER( sailorwa )	/* (c) 1993 */
	DRIVER( sailorwr )	/* (c) 1993 */
	DRIVER( wcatcher )	/* (c) 1993 */
	DRIVER( jituroku )	/* (c) 1993 Windom */
	DRIVER( yosimoto )	/* (c) 1994 Nichibutsu/Yoshimoto Kougyou */
	DRIVER( psailor1 )	/* (c) 1994 SPHINX */
	DRIVER( psailor2 )	/* (c) 1994 SPHINX */
	DRIVER( otatidai )	/* (c) 1995 SPHINX */
	DRIVER( ngpgal )	/* (c) 1991 */
	DRIVER( mjgottsu )	/* (c) 1991 */
	DRIVER( bakuhatu )	/* (c) 1991 */
	DRIVER( cmehyou )	/* (c) 1992 Nichibutsu/Kawakusu */
	DRIVER( mmehyou )	/* (c) 1992 Nichibutsu/Kawakusu */
	DRIVER( mjkoiura )	/* (c) 1992 */
	DRIVER( mkoiuraa )	/* (c) 1992 */
	DRIVER( imekura )	/* (c) 1994 SPHINX/AV JAPAN */
	DRIVER( mscoutm )	/* (c) 1994 SPHINX/AV JAPAN */
	DRIVER( mjegolf )	/* (c) 1994 FUJIC/AV JAPAN */

	DRIVER( mhhonban )	/* (c) 199? */
	DRIVER( 4psimasy )	/* (c) 1994 */
	DRIVER( musobana )	/* (c) 1995 */
	DRIVER( nyanpai )	/* (c) 1996 */

	/* "Phoenix hardware" (and variations) games */
	DRIVER( safarir )	/* Shin Nihon Kikaku (SNK) */
	DRIVER( safarirj )	/* Shin Nihon Kikaku (SNK) */
	DRIVER( phoenix )	/* (c) 1980 Amstar */
	DRIVER( phoenixb )	/* (c) 1980 Amstar + Centuri license */
	DRIVER( phoenixt )	/* (c) 1980 Taito */
	DRIVER( phoenix3 )	/* bootleg */
	DRIVER( phoenixc )	/* bootleg */
	DRIVER( condor )	/* bootleg */
	DRIVER( falcon )	/* bootleg */
	DRIVER( vautour )	/* bootleg (Jeutel) */
	DRIVER( vautourz )	/* bootleg */
	DRIVER( griffon )	/* bootleg (Videotron) */
	DRIVER( falconz )	/* bootleg */
	DRIVER( pleiads )	/* (c) 1981 Tehkan */
	DRIVER( pleiadbl )	/* bootleg */
	DRIVER( pleiadce )	/* (c) 1981 Centuri + Tehkan */
	DRIVER( capitol )	/* bootleg? */
	DRIVER( germwars )	/* (c) 1982 Microtrain (Seevend Automaten) */
	DRIVER( survival )	/* (c) 1982 Microtrain (Rock-Ola) */
	DRIVER( naughtyb )	/* (c) 1982 Jaleco */
	DRIVER( naughtyba )	/* bootleg */
	DRIVER( naughtybc )	/* (c) 1982 Jaleco + Cinematronics */
	DRIVER( popflame )	/* (c) 1982 Jaleco */
	DRIVER( popflamea )	/* (c) 1982 Jaleco */
	DRIVER( popflameb )	/* (c) 1982 Jaleco */
	DRIVER( trvmstr )	/* (c) 1985 Enerdyne Technologies Inc. */
	DRIVER( trvmstra )	/* (c) 1985 Enerdyne Technologies Inc. */
	DRIVER( trvgns )	/* (c) 198? Enerdyne Technologies Inc. */



	/* Namco games (plus some intruders on similar hardware) */
	DRIVER( geebee )	/* [1978] Namco */
	DRIVER( geebeea )	/* [1978] Namco (Alca license) */
	DRIVER( geebeeb )	/* [1978] Namco (F.lli Bertolino license) */
	DRIVER( geebeeg )	/* [1978] Namco (Gremlin license) */
	DRIVER( bombbee )	/* [1979] Namco */
	DRIVER( cutieq )	/* (c) 1979 Namco */
	DRIVER( navarone )	/* (c) 1980 Namco */
	DRIVER( kaitein )	/* [1980] K.K. Tokki (Namco license) */
	DRIVER( kaitei )	/* [1980] K.K. Tokki */
	DRIVER( sos )		/* [1979] K.K. Tokki (Namco license) */
	DRIVER( tankbatt )	/* (c) 1980 Namco */
	DRIVER( tankbattb )	/* bootleg */
	DRIVER( warpwarp )	/* (c) 1981 Namco */
	DRIVER( warpwarpr )	/* (c) 1981 Rock-Ola - the high score table says "NAMCO" */
	DRIVER( warpwarpr2 )	/* (c) 1981 Rock-Ola - the high score table says "NAMCO" */
	DRIVER( rallyx )	/* (c) 1980 Namco */
	DRIVER( rallyxm )	/* (c) 1980 Midway */
	DRIVER( nrallyx )	/* (c) 1981 Namco */
	DRIVER( nrallyxb )	/* (c) 1981 Namco */
	DRIVER( jungler )	/* GX327 (c) 1981 Konami */
	DRIVER( junglers )	/* GX327 (c) 1981 Stern */
	DRIVER( tactcian )	/* GX335 (c) 1982 Sega */
	DRIVER( tactcian2 )	/* GX335 (c) 1981 Sega */
	DRIVER( locomotn )	/* GX359 (c) 1982 Konami + Centuri license */
	DRIVER( gutangtn )	/* GX359 (c) 1982 Konami */
	DRIVER( gutangtns )	/* GX359 (c) 1982 Konami + Sega license */
	DRIVER( cottong )	/* bootleg */
	DRIVER( commsega )	/* (c) 1983 Sega */
	/* the following ones all have a custom I/O chip */
	DRIVER( bosco )		/* (c) 1981 */
	DRIVER( bosco3 )	/* (c) 1981 */
	DRIVER( bosco1 )	/* (c) 1981 */
	DRIVER( bosco1o )	/* (c) 1981 */
	DRIVER( boscomd )	/* (c) 1981 Midway */
	DRIVER( boscomdo )	/* (c) 1981 Midway */
	DRIVER( galaga )	/* (c) 1981 */
	DRIVER( galagao )	/* (c) 1981 */
	DRIVER( galagamw )	/* (c) 1981 Midway */
	DRIVER( galagamk )	/* (c) 1981 Midway */
	DRIVER( gallag )	/* bootleg */
	DRIVER( gatsbee )	/* (c) 1984 Uchida / hack */
	DRIVER( galaga84 )
	DRIVER( galagost )
	DRIVER( galagap )
	DRIVER( galaga01 )
	DRIVER( galaga02 )
	DRIVER( digdug )	/* (c) 1982 */
	DRIVER( digdug1 )	/* (c) 1982 */
	DRIVER( digdugat )	/* 136007   (c) 1982 Atari */
	DRIVER( digdugat1 )	/* 136007   (c) 1982 Atari */
	DRIVER( dzigzag )	/* bootleg */
	DRIVER( xevious )	/* (c) 1982 */
	DRIVER( xeviousa )	/* 136018   (c) 1982 + Atari license */
	DRIVER( xeviousb )	/* 136018   (c) 1982 + Atari license */
	DRIVER( xeviousc )	/* 136018   (c) 1982 + Atari license */
	DRIVER( xevios )	/* bootleg */
	DRIVER( battles )	/* bootleg */
	DRIVER( sxevious )	/* (c) 1984 */
	DRIVER( superpac )	/* (c) 1982 */
	DRIVER( superpacm )	/* (c) 1982 Midway */
	DRIVER( pacnpal )	/* (c) 1983 */
	DRIVER( pacnpal2 )	/* (c) 1983 */
	DRIVER( pacnchmp )	/* (c) 1983 */
	DRIVER( phozon )	/* (c) 1983 */
	DRIVER( mappy )		/* (c) 1983 */
	DRIVER( mappyj )	/* (c) 1983 */
	DRIVER( digdug2 )	/* (c) 1985 */
	DRIVER( digdug2o )	/* (c) 1985 */
	DRIVER( todruaga )	/* (c) 1984 */
	DRIVER( todruagao )	/* (c) 1984 */
	DRIVER( motos )		/* (c) 1985 */
	DRIVER( grobda )	/* (c) 1984 */
	DRIVER( grobda2 )	/* (c) 1984 */
	DRIVER( grobda3 )	/* (c) 1984 */
	DRIVER( gaplus )	/* (c) 1984 */
	DRIVER( galaga3 )	/* (c) 1984 */
	DRIVER( gaplusd )	/* (c) 1984 */
	DRIVER( galaga3a )	/* (c) 1984 */
	DRIVER( galaga3m )	/* (c) 1984 */
	DRIVER( galaga3c )	/* (c) 1984 */
	/* Libble Rabble board (first Japanese game using a 68000) */
	DRIVER( liblrabl )	/* (c) 1983 */
	DRIVER( toypop )	/* (c) 1986 */
	/* Z8000 games */
	DRIVER( polepos )	/* (c) 1982  */
	DRIVER( poleposj )	/* (c) 1982  */
	DRIVER( poleposa1 )	/* 136014   (c) 1982 + Atari license */
	DRIVER( poleposa2 )	/* 136014   (c) 1982 + Atari license */
	DRIVER( topracer )	/* bootleg */
	DRIVER( topracera )	/* bootleg */
	DRIVER( topracern )	/* bootleg */
	DRIVER( polepos2 )	/* (c) 1983 */
	DRIVER( polepos2a )	/* 136014   (c) 1983 + Atari license */
	DRIVER( polepos2b )	/* bootleg */
	/* no custom I/O in the following, HD63701 (or compatible) microcontroller instead */
	DRIVER( pacland )	/* (c) 1984 */
	DRIVER( paclandj )	/* (c) 1984 */
	DRIVER( paclandjo )	/* (c) 1984 */
	DRIVER( paclandm )	/* (c) 1984 Midway */
	DRIVER( drgnbstr )	/* (c) 1984 */
	DRIVER( skykid )	/* (c) 1985 */
	DRIVER( skykido )	/* (c) 1985 */
	DRIVER( skykidd )	/* (c) 1985 */
	DRIVER( aliensec )	/* (c) 1985 */
	DRIVER( baraduke )	/* (c) 1985 */
	DRIVER( metrocrs )	/* (c) 1985 */
	DRIVER( metrocrsa )	/* (c) 1985 */

	/* Namco System 86 games */
	DRIVER( hopmappy )	/* (c) 1986 */
	DRIVER( skykiddx )	/* (c) 1986 */
	DRIVER( skykiddxo )	/* (c) 1986 */
	DRIVER( roishtar )	/* (c) 1986 */
	DRIVER( genpeitd )	/* (c) 1986 */
	DRIVER( rthunder )	/* (c) 1986 new version */
	DRIVER( rthunder1 )	/* (c) 1986 old version */
	DRIVER( wndrmomo )	/* (c) 1987 */

	/* Thunder Ceptor HW */
	DRIVER( tceptor )	/* (c) 1986 */
	DRIVER( tceptor2 )	/* (c) 1986 */

	/* Namco System 1 games */
	DRIVER( shadowld )	/* (c) 1987 */
	DRIVER( youkaidk2 )	/* (c) 1987 (Japan new version) */
	DRIVER( youkaidk1 )	/* (c) 1987 (Japan old version) */
	DRIVER( dspirit )	/* (c) 1987 new version */
	DRIVER( dspirit1 )	/* (c) 1987 old version */
	DRIVER( blazer )	/* (c) 1987 (Japan) */
	DRIVER( quester )	/* (c) 1987 (Japan) */
	DRIVER( pacmania )	/* (c) 1987 */
	DRIVER( pacmaniaj )	/* (c) 1987 (Japan) */
	DRIVER( galaga88 )	/* (c) 1987 */
	DRIVER( galaga88j )	/* (c) 1987 (Japan) */
	DRIVER( ws )		/* (c) 1988 (Japan) */
	DRIVER( berabohm )	/* (c) 1988 (Japan) */
	DRIVER( berabohmb )	/* (c) 1988 (Japan) */
				/* 1988 Alice in Wonderland (English version of Marchen maze) */
	DRIVER( mmaze )		/* (c) 1988 (Japan) */
	DRIVER( bakutotu )	/* (c) 1988 (Japan) */
	DRIVER( wldcourt )	/* (c) 1988 (Japan) */
	DRIVER( splatter )	/* (c) 1988 (World) */
	DRIVER( splatter2 )	/* (c) 1988 (World) */
	DRIVER( splatterj )	/* (c) 1988 (Japan) */
	DRIVER( faceoff )	/* (c) 1988 (Japan) */
	DRIVER( rompers )	/* (c) 1989 (Japan) */
	DRIVER( romperso )	/* (c) 1989 (Japan) */
	DRIVER( blastoff )	/* (c) 1989 (Japan) */
	DRIVER( ws89 )		/* (c) 1989 (Japan) */
	DRIVER( dangseed )	/* (c) 1989 (Japan) */
	DRIVER( ws90 )		/* (c) 1990 (Japan) */
	DRIVER( pistoldm )	/* (c) 1990 (Japan) */
	DRIVER( boxyboy )	/* (c) 1990 (US) */
	DRIVER( boxyboya )	/* (c) 1990 (US) */
	DRIVER( soukobdx )	/* (c) 1990 (Japan) */
	DRIVER( puzlclub )	/* (c) 1990 (Japan) */
	DRIVER( tankfrce )	/* (c) 1991 (US) */
	DRIVER( tankfrcej )	/* (c) 1991 (Japan) */

	/* Namco System 2 games */
	DRIVER( finallap )	/* 87.12 Final Lap */
	DRIVER( finallapd )	/* 87.12 Final Lap */
	DRIVER( finallapc )	/* 87.12 Final Lap */
	DRIVER( finallapjc )	/* 87.12 Final Lap */
	DRIVER( finallapjb )	/* 87.12 Final Lap */
	DRIVER( assault )	/* (c) 1988 */
	DRIVER( assaultj )	/* (c) 1988 (Japan) */
	DRIVER( assaultp )	/* (c) 1988 (Japan) */
	DRIVER( metlhawk )	/* (c) 1988 */
	DRIVER( metlhawkj )	/* (c) 1988 */
	DRIVER( ordyne )	/* (c) 1988 */
	DRIVER( ordyneje )	/* (c) 1988 */
	DRIVER( ordynej )	/* (c) 1988 */
	DRIVER( mirninja )	/* (c) 1988 (Japan) */
	DRIVER( phelios )	/* (c) 1988 (Japan) */
	DRIVER( pheliosj )	/* (c) 1988 (Japan) */
	DRIVER( dirtfoxj )	/* (c) 1989 (Japan) */
	DRIVER( fourtrax )	/* 89.11 */
	DRIVER( valkyrie )	/* (c) 1989 (Japan) */
	DRIVER( finehour )	/* (c) 1989 (Japan) */
	DRIVER( burnforc )	/* (c) 1989 (Japan) */
	DRIVER( burnforco )	/* (c) 1989 (Japan) */
	DRIVER( marvland )	/* (c) 1989 (US) */
	DRIVER( marvlandup )	/* (c) 1989 (US) */
	DRIVER( kyukaidk )	/* (c) 1990 (Japan) */
	DRIVER( kyukaidko )	/* (c) 1990 (Japan) */
	DRIVER( dsaber )	/* (c) 1990 */
	DRIVER( dsabera )	/* (c) 1990 */
	DRIVER( dsaberj )	/* (c) 1990 (Japan) */
	DRIVER( finalap2 )	/* 90.8  Final Lap 2 */
	DRIVER( finalap2j )	/* 90.8  Final Lap 2 (Japan) */
	DRIVER( gollygho )	/* 91.7  Golly Ghost */
	DRIVER( rthun2 )	/* (c) 1990 */
	DRIVER( rthun2j )	/* (c) 1990 (Japan) */
	DRIVER( sgunner )	/* (c) 1990 */
	DRIVER( sgunnerj )	/* (c) 1990 */
	DRIVER( sgunner2 )	/* (c) 1991 (US) */
	DRIVER( sgunner2j )	/* (c) 1991 (Japan) */
	DRIVER( cosmogng )	/* (c) 1991 (US) */
	DRIVER( cosmogngj )	/* (c) 1991 (Japan) */
	DRIVER( bubbletr )	/* (c) 1992 */
	DRIVER( finalap3 )	/* 92.9  Final Lap 3 */
	DRIVER( finalap3j )	/* 92.9  Final Lap 3 */
	DRIVER( luckywld )	/* (c) 1992 */
	DRIVER( luckywldj )	/* (c) 1992 */
	DRIVER( suzuka8h )	/* (c) 1992 (World) */
	DRIVER( suzuka8hj )	/* (c) 1992 (Japan) */
	DRIVER( sws )		/* (c) 1992 (Japan) */
	DRIVER( sws92 )		/* (c) 1992 (Japan) */
	DRIVER( sws92g )	/* (c) 1992 (Japan) */
	DRIVER( suzuk8h2 )	/* (c) 1993 (World) */
	DRIVER( sws93 )		/* (c) 1993 (Japan) */

	/* Namco FL games */
	DRIVER( speedrcr )	/* (c) 1995 */
	DRIVER( finalapr )	/* (c) 1994 */
	DRIVER( finalapr1 )	/* (c) 1994 */
	DRIVER( finalaprj )	/* (c) 1994 */
	DRIVER( finalaprj1 )	/* (c) 1994 */

	/* Namco NA-1 / NA-2 System games */
	DRIVER( bkrtmaq )	/* (c) 1992 (Japan) */
	DRIVER( cgangpzl )	/* (c) 1992 (US) */
	DRIVER( cgangpzlj )	/* (c) 1992 (Japan) */
	DRIVER( exvania )	/* (c) 1992 (Japan) */
	DRIVER( exvaniaj )	/* (c) 1992 (Japan) */
	DRIVER( fghtatck )	/* (c) 1992 (US) */
	DRIVER( fa )		/* (c) 1992 (Japan) */
	DRIVER( knckhead )	/* (c) 1992 (World) */
	DRIVER( knckheadj )	/* (c) 1992 (Japan) */
	DRIVER( swcourt )	/* (c) 1992 (Japan) */
	DRIVER( swcourtj )	/* (c) 1992 (Japan) */
	DRIVER( emeralda )	/* (c) 1993 (Japan) */
	DRIVER( emeraldajb )	/* (c) 1993 (Japan) */
	DRIVER( emeraldaj )	/* (c) 1993 (Japan) */
	DRIVER( numanath )	/* (c) 1993 (World) */
	DRIVER( numanathj )	/* (c) 1993 (Japan) */
	DRIVER( quiztou )	/* (c) 1993 (Japan) */
	DRIVER( tinklpit )	/* (c) 1993 (Japan) */
	DRIVER( xday2 )		/* (c) 1995 (Japan) */

	/* Namco NB-1 / NB-2 System games */
	DRIVER( nebulray )	/* (c) 1994 (World) */
	DRIVER( nebulrayj )	/* (c) 1994 (Japan) */
	DRIVER( ptblank )	/* (c) 1994 */
	DRIVER( gunbuletj )	/* (c) 1994 (Japan) */
	DRIVER( gslugrsj )	/* (c) 1993 (Japan) */
	DRIVER( gslgr94u )	/* (c) 1994 */
	DRIVER( sws95 )		/* (c) 1995 (Japan) */
	DRIVER( sws96 )		/* (c) 1996 (Japan) */
	DRIVER( sws97 )		/* (c) 1997 (Japan) */
	DRIVER( vshoot )	/* (c) 1994 */
	DRIVER( outfxies )	/* (c) 1994 */
	DRIVER( outfxiesj )	/* (c) 1994 (Japan) */
	DRIVER( machbrkr )	/* (c) 1995 (Japan) */
	DRIVER( machbrkrj )	/* (c) 1995 (Japan) */

	/* Namco / Cosmodog */
	DRIVER( dkmb )		/* (c) 2003 Namco / Nintendo / Cosmodog */

	/* Namco ND-1 games */
	DRIVER( ncv1 )		/* (c) 1995 */
	DRIVER( ncv1j )		/* (c) 1995 (Japan) */
	DRIVER( ncv1j2 )	/* (c) 1995 (Japan) */
	DRIVER( ncv2 )		/* (c) 1996 */
	DRIVER( ncv2j )		/* (c) 1996 (Japan) */

	/* Namco System 21 games */
	DRIVER( winrun )
	DRIVER( winrungp )
	DRIVER( winrun91 )
	DRIVER( solvalou )	/* (c) 1991 (Japan) */
	DRIVER( starblad )	/* (c) 1991 */
	DRIVER( starbladj )	/* (c) 1991 */
	DRIVER( driveyes )	/* (c) 1992? */
				/* 1992, ShimDrive */
	DRIVER( aircombj )	/* (c) 1992 (Japan) */
	DRIVER( aircomb )	/* (c) 1992 (US) */
	DRIVER( cybsled )	/* (c) 1993 */
	DRIVER( cybsleda )	/* (c) 1993 */

	/* Namco System 22 games */
	DRIVER( ridgerac )
	DRIVER( ridgeraca )
	DRIVER( ridgeracb )
	DRIVER( ridgeracc )
	DRIVER( ridgeracj )
	DRIVER( ridgera2 )
	DRIVER( ridgera2j )
	DRIVER( ridgera2ja )
	DRIVER( ridgera28 )
	DRIVER( cybrcomm )
	DRIVER( raverace )
	DRIVER( raveracej )
	DRIVER( raveraceja )
	DRIVER( acedrive )
	DRIVER( victlap )
	DRIVER( victlapa )
	DRIVER( victlapj )
	DRIVER( alpinerd )
	DRIVER( alpinerc )
	DRIVER( alpinerjc )
	DRIVER( airco22b )
	DRIVER( cybrcycc )
	DRIVER( cybrcyccj )
	DRIVER( dirtdash )
	DRIVER( dirtdasha )
	DRIVER( dirtdashb )
	DRIVER( dirtdashj )
	DRIVER( timecris )
	DRIVER( timecrisa )
	DRIVER( timecrisj )
	DRIVER( propcycl )
	DRIVER( propcyclj )
	DRIVER( alpines )
	DRIVER( tokyowar )
	DRIVER( tokyowarj )
	DRIVER( aquajet )
	DRIVER( alpinr2b )
	DRIVER( alpinr2a )
	DRIVER( adillor )
	DRIVER( adillorj )

	/* Namco System 23 */
	DRIVER( timecrs2 )	/* (c) 1997 */
	DRIVER( 500gp )		/* (c) 1999 */
	DRIVER( finfurl2 )	/* (c) 1998 */
	DRIVER( finfurl2j )	/* (c) 1998 */


	/* Universal games */
	DRIVER( cosmicg )	/* 7907 (c) 1979 */
	DRIVER( cosmica )	/* 7910 (c) [1979] */
	DRIVER( cosmica2a )	/* 7910 (c) 1979 */
	DRIVER( panic )		/* (c) 1980 */
	DRIVER( panic2 )	/* (c) 1980 */
	DRIVER( panic3 )	/* (c) 1980 */
	DRIVER( panich )	/* (c) 1980 */
	DRIVER( panicger )	/* (c) 1980 */
	DRIVER( zerohour )	/* 8011 (c) Universal */
	DRIVER( zerohoura )	/* 8011 (c) Universal */
	DRIVER( zerohouri )	/* bootleg */
	DRIVER( redclash )	/* (c) 1981 Kaneko */
	DRIVER( redclasht )	/* (c) 1981 Kaneko (Tehkan license) */
	DRIVER( redclashta )	/* (c) 1981 Kaneko (Tehkan license) */
	DRIVER( redclashs )	/* (c) 1982 Kaneko (Suntronics license) */
	DRIVER( magspot )	/* ???? (c) [1980] */
	DRIVER( magspot2 )	/* 8013 (c) [1980] */
	DRIVER( devzone )	/* 8022 (c) [1980] */
	DRIVER( devzone2 )	/* 8022 (c) [1980] */
	DRIVER( nomnlnd )	/* (c) [1980?] */
	DRIVER( nomnlndg )	/* (c) [1980?] + Gottlieb */
	DRIVER( cheekyms )	/* (c) 1980 Universal */
	DRIVER( ladybug )	/* (c) 1981 */
	DRIVER( ladybugb )	/* bootleg */
	DRIVER( ladybugb2 )	/* bootleg */
	DRIVER( snapjack )	/* (c) */
	DRIVER( sraider )	/* (c) 1982 Universal */
        DRIVER( mrsdyna )	/* (c) 1982 Universal */
	DRIVER( cavenger )	/* (c) 1981 */
	DRIVER( dorodon )	/* Falcon */
	DRIVER( dorodon2 )	/* Falcon */
	DRIVER( mrdo )		/* (c) 1982 */
	DRIVER( mrdoy )		/* (c) 1982 */
	DRIVER( mrdot )		/* (c) 1982 + Taito license */
	DRIVER( mrdofix )	/* (c) 1982 + Taito license */
	DRIVER( mrlo )		/* bootleg */
	DRIVER( mrdu )		/* bootleg */
	DRIVER( yankeedo )	/* bootleg */
	DRIVER( docastle )	/* (c) 1983 */
	DRIVER( docastle2 )	/* (c) 1983 */
	DRIVER( docastleo )	/* (c) 1983 */
	DRIVER( douni )		/* (c) 1983 */
	DRIVER( dorunrun )	/* (c) 1984 */
	DRIVER( dorunrun2 )	/* (c) 1984 */
	DRIVER( dorunrunc )	/* (c) 1984 */
	DRIVER( dorunrunca )	/* (c) 1984 */
	DRIVER( spiero )	/* (c) 1987 */
	DRIVER( dowild )	/* (c) 1984 */
	DRIVER( jjack )		/* (c) 1984 */
	DRIVER( kickridr )	/* (c) 1984 */
	DRIVER( idsoccer )	/* (c) 1985 */

	/* Nintendo games */
	DRIVER( spacefev )	/* (c) 1979 Nintendo */
	DRIVER( spacefevo )	/* (c) 1979 Nintendo */
	DRIVER( blockfvr )	/* (c) 1978 Nintendo */
	DRIVER( mmagic )	/* (c) 1979 Nintendo */
	DRIVER( spacefevo2 )	/* (c) 1979 Nintendo */
	DRIVER( highsplt )	/* (c) 1979 Nintendo */
	DRIVER( highsplta )	/* (c) 1979 Nintendo */
	DRIVER( spacelnc )	/* (c) 1979 Nintendo */
	DRIVER( sheriff )	/* (c) 1979 Nintendo */
	DRIVER( bandido )	/* (c) 1980 Exidy */
	DRIVER( helifire )	/* (c) 1980 Nintendo */
	DRIVER( helifirea )	/* (c) 1980 Nintendo */
	DRIVER( radarscp )	/* (c) 1980 Nintendo */
	DRIVER( radarscpc )	/* (c) 1980 Nintendo */
	DRIVER( dkong )		/* (c) 1981 Nintendo of America */
	DRIVER( dkongo )	/* (c) 1981 Nintendo */
	DRIVER( dkongj )	/* (c) 1981 Nintendo */
	DRIVER( dkongjo )	/* (c) 1981 Nintendo */
	DRIVER( dkongjo1 )	/* (c) 1981 Nintendo */
	DRIVER( dkongjr )	/* (c) 1982 Nintendo of America */
	DRIVER( dkongjrj )	/* (c) 1982 Nintendo */
	DRIVER( dkongjnrj )	/* (c) 1982 Nintendo */
	DRIVER( dkongjrb )	/* bootleg */
	DRIVER( dkongjre )	/* (c) 1982 Nintendo of America */
	DRIVER( dkong3 )	/* (c) 1983 Nintendo of America */
	DRIVER( dkong3j )	/* (c) 1983 Nintendo */
	DRIVER( dkong3b )	/* bootleg */
	DRIVER( mario )		/* (c) 1983 Nintendo of America */
	DRIVER( mariog )	/* (c) 1983 Nintendo of America */
	DRIVER( marioj )	/* (c) 1983 Nintendo */
	DRIVER( masao )		/* bootleg */
	DRIVER( pestplce )	/* bootleg on donkey kong hw */
	DRIVER( spclforc )
	DRIVER( spcfrcii )
	DRIVER( 8ballact )
	DRIVER( 8ballact2 )
	DRIVER( shootgal )
	DRIVER( drakton )
	DRIVER( strtheat )
	DRIVER( hunchbkd )	/* (c) 1983 Century */
	DRIVER( sbdk )		/* (c) 1984 Century */
	DRIVER( herbiedk )	/* (c) 1984 CVS */
	DRIVER( herodk )	/* (c) 1984 Seatongrove + Crown license */
	DRIVER( herodku )	/* (c) 1984 Seatongrove + Crown license */
	DRIVER( skyskipr )	/* (c) 1981 */
	DRIVER( popeye )	/* (c) 1982 */
	DRIVER( popeyeu )	/* (c) 1982 */
	DRIVER( popeyef )	/* (c) 1982 */
	DRIVER( popeyeb2 )	/* bootleg */
	DRIVER( punchout )	/* (c) 1984 */
	DRIVER( punchouta )	/* (c) 1984 */
	DRIVER( spnchout )	/* (c) 1984 */
	DRIVER( spnchoutj )	/* (c) 1984 (Japan) */
	DRIVER( armwrest )	/* (c) 1985 */
	DRIVER( dkongx )	/* (c) 2015 Braze Tech Upgrade Kit */
	DRIVER( dkong21 )
	DRIVER( dkong25 )
	DRIVER( dkongex )
	DRIVER( dkongp )
	DRIVER( dkpace )
	DRIVER( dkongce )
	DRIVER( dkrndmzr )
	DRIVER( dkbarpal )
	DRIVER( dkongan )
	DRIVER( dkchrmx )
	DRIVER( dkspkyrmx )
	DRIVER( dkongte )
	DRIVER( dkremix )
	DRIVER( dkongtj )
	DRIVER( dkwizard )
	DRIVER( dkonghh )
	DRIVER( dkongrev )
	DRIVER( dkongotr )
	DRIVER( dkongitd )
	DRIVER( dkongrnd )
	DRIVER( dkfreerun )

	/* Nintendo Playchoice 10 games */
	DRIVER( playch10 )
	DRIVER( pc_tenis )	/* (c) 1983 Nintendo */
	DRIVER( pc_mario )	/* (c) 1983 Nintendo */
	DRIVER( pc_bball )	/* (c) 1984 Nintendo of America */
	DRIVER( pc_bfght )	/* (c) 1984 Nintendo */
	DRIVER( pc_ebike )	/* (c) 1984 Nintendo */
	DRIVER( pc_golf )	/* (c) 1984 Nintendo */
	DRIVER( pc_kngfu )	/* (c) 1984 Irem (Nintendo license) */
	DRIVER( pc_1942 )	/* (c) 1985 Capcom */
	DRIVER( pc_smb )	/* (c) 1985 Nintendo */
	DRIVER( pc_vball )	/* (c) 1986 Nintendo */
	DRIVER( pc_duckh )	/* (c) 1984 Nintendo */
	DRIVER( pc_hgaly )	/* (c) 1984 Nintendo */
	DRIVER( pc_wgnmn )	/* (c) 1984 Nintendo */
	DRIVER( pc_grdus )	/* (c) 1986 Konami */
	DRIVER( pc_grdue )	/* (c) 1986 Konami */
	DRIVER( pc_tkfld )	/* (c) 1987 Konami (Nintendo of America license) */
	DRIVER( pc_pwrst )	/* (c) 1986 Nintendo */
	DRIVER( pc_trjan )	/* (c) 1986 Capcom USA (Nintendo of America license) */
	DRIVER( pc_cvnia )	/* (c) 1987 Konami (Nintendo of America license) */
	DRIVER( pc_dbldr )	/* (c) 1987 Konami (Nintendo of America license) */
	DRIVER( pc_rnatk )	/* (c) 1987 Konami (Nintendo of America license) */
	DRIVER( pc_rygar )	/* (c) 1987 Tecmo (Nintendo of America license) */
	DRIVER( pc_cntra )	/* (c) 1988 Konami (Nintendo of America license) */
	DRIVER( pc_goons )	/* (c) 1986 Konami */
	DRIVER( pc_mtoid )	/* (c) 1986 Nintendo */
	DRIVER( pc_radrc )	/* (c) 1987 Square */
	DRIVER( pc_miket )	/* (c) 1987 Nintendo */
	DRIVER( pc_rcpam )	/* (c) 1987 Rare */
	DRIVER( pc_ngaid )	/* (c) 1989 Tecmo (Nintendo of America license) */
	DRIVER( pc_tmnt )	/* (c) 1989 Konami (Nintendo of America license) */
	DRIVER( pc_ftqst )	/* (c) 1989 Sunsoft (Nintendo of America license) */
	DRIVER( pc_bstar )	/* (c) 1989 SNK (Nintendo of America license) */
	DRIVER( pc_tbowl )	/* (c) 1989 Tecmo (Nintendo of America license) */
	DRIVER( pc_drmro )	/* (c) 1990 Nintendo */
	DRIVER( pc_bload )	/* (c) 1990 Jaleco (Nintendo of America license) */
	DRIVER( pc_ynoid )	/* (c) 1990 Capcom USA (Nintendo of America license) */
	DRIVER( pc_rrngr )	/* (c) Capcom USA (Nintendo of America license) */
	DRIVER( pc_ddrgn )
	DRIVER( pc_gntlt )	/* (c) 1985 Atari / Tengen (Nintendo of America license) */
	DRIVER( pc_smb2 )	/* (c) 1988 Nintendo */
	DRIVER( pc_smb3 )	/* (c) 1988 Nintendo */
	DRIVER( pc_mman3 )	/* (c) 1990 Capcom USA (Nintendo of America license) */
	DRIVER( pc_galag )
	DRIVER( pc_mman5 )
	DRIVER( pc_pacm )
	DRIVER( pc_smb3_ps01 )
	DRIVER( pc_radr2 )	/* (c) 1990 Square (Nintendo of America license) */
	DRIVER( pc_suprc )	/* (c) 1990 Konami (Nintendo of America license) */
	DRIVER( pc_tmnt2 )	/* (c) 1990 Konami (Nintendo of America license) */
	DRIVER( pc_wcup )	/* (c) 1990 Technos Japan (Nintendo license) */
	DRIVER( pc_ngai2 )	/* (c) 1990 Tecmo (Nintendo of America license) */
	DRIVER( pc_ngai3 )	/* (c) 1991 Tecmo (Nintendo of America license) */
	DRIVER( pc_pwbld )	/* (c) 1991 Taito (Nintendo of America license) */
	DRIVER( pc_rkats )	/* (c) 1991 Atlus (Nintendo of America license) */
	DRIVER( pc_ttoon )	/* (c) 1991 Konami (Nintendo of America license) */
	DRIVER( pc_pinbt )	/* (c) 1988 Rare (Nintendo of America license) */
	DRIVER( pc_cshwk )	/* (c) 1989 Rare (Nintendo of America license) */
	DRIVER( pc_sjetm )	/* (c) 1990 Rare */
	DRIVER( pc_moglf )	/* (c) 1991 Nintendo */

	/* Nintendo VS games */
	DRIVER( btlecity )	/* (c) 1985 Namco */
	DRIVER( starlstr )	/* (c) 1985 Namco */
	DRIVER( cstlevna )	/* (c) 1987 Konami */
	DRIVER( cluclu )	/* (c) 1984 Nintendo */
	DRIVER( drmario )	/* (c) 1990 Nintendo */
	DRIVER( duckhunt )	/* (c) 1985 Nintendo */
	DRIVER( excitebk )	/* (c) 1984 Nintendo */
	DRIVER( excitebko )	/* (c) 1984 Nintendo */
	DRIVER( excitebkj )	/* (c) 1984 Nintendo */
	DRIVER( goonies )	/* (c) 1986 Konami */
	DRIVER( hogalley )	/* (c) 1985 Nintendo */
	DRIVER( iceclimb )	/* (c) 1984 Nintendo */
	DRIVER( iceclimba )	/* (c) 1984 Nintendo */
	DRIVER( ladygolf )	/* (c) 1984 Nintendo */
	DRIVER( ladygolfe )	/* (c) 1984 Nintendo */
	DRIVER( nvs_machrider )	/* (c) 1985 Nintendo */
	DRIVER( nvs_machridera )	/* (c) 1985 Nintendo */
	DRIVER( rbibb )		/* (c) 1987 Namco */
	DRIVER( rbibba )	/* (c) 1987 Namco */
	DRIVER( suprmrio )	/* (c) 1986 Nintendo */
	DRIVER( suprmrioa )	/* (c) 1986 Nintendo */
	DRIVER( skatekds )	/* (c) 1988 hack */
	DRIVER( vsskykid )	/* (c) 1986 Namco */
	DRIVER( tkoboxng )	/* (c) 1987 Data East */
	DRIVER( smgolf )	/* (c) 1984 Nintendo */
	DRIVER( smgolfj )	/* (c) 1984 Nintendo */
	DRIVER( vspinbal )	/* (c) 1984 Nintendo */
	DRIVER( vspinbalj )	/* (c) 1984 Nintendo */
	DRIVER( vsslalom )	/* (c) 1986 Nintendo */
	DRIVER( vssoccer )	/* (c) 1985 Nintendo */
	DRIVER( vssoccera )	/* (c) 1985 Nintendo */
	DRIVER( vsgradus )	/* (c) 1986 Konami */
	DRIVER( nvs_platoon )	/* (c) 1987 Ocean */
	DRIVER( vstetris )	/* (c) 1988 Atari */
	DRIVER( nvs_mightybj )	/* (c) 1986 Tecmo */
	DRIVER( jajamaru )	/* (c) 1985 Jaleco */
	DRIVER( topgun )	/* (c) 1987 Konami */
	DRIVER( bnglngby )	/* (c) 1985 Nintendo / Broderbund Software Inc. */
	DRIVER( vstennis )	/* (c) 1984 Nintendo */
	DRIVER( vstennisa )	/* (c) 1984 Nintendo */
	DRIVER( vstennisb )	/* (c) 1984 Nintendo */
	DRIVER( wrecking )	/* (c) 1984 Nintendo */
	DRIVER( balonfgt )	/* (c) 1984 Nintendo */
	DRIVER( vsmahjng )	/* (c) 1984 Nintendo */
	DRIVER( vsbball )	/* (c) 1984 Nintendo */
	DRIVER( vsbballj )	/* (c) 1984 Nintendo */
	DRIVER( vsbballja )	/* (c) 1984 Nintendo */
	DRIVER( vsbballjb )	/* (c) 1984 Nintendo */
	DRIVER( iceclmrd )	/* (c) 1984 Nintendo */
	DRIVER( vsgshoe )	/* (c) 1986 Nintendo */
	DRIVER( supxevs )
	DRIVER( vsfdf )
	DRIVER( smgolfb )

	/* NES clones and plug & play */
	DRIVER( afbm7800 )
	DRIVER( dnce2000 )
	DRIVER( glkdance )
	DRIVER( flshdnce )
	DRIVER( twindncr )
	DRIVER( croaky )
	DRIVER( papsudok )
	DRIVER( nytsudo )
	DRIVER( vtvppong )
	DRIVER( pjoypj001 )
	DRIVER( dancexpt )
	DRIVER( vtvsocr )
	DRIVER( danzkara )
	DRIVER( digezlg )
	DRIVER( racechl8 )
	DRIVER( pv95in1 )
	DRIVER( rumblstn )
	DRIVER( nvbaseb )
	DRIVER( 2pathlet )
	DRIVER( nes9in1 )

	/* Nintendo Super System Games */
	DRIVER( nss )
	DRIVER( nss_ssoc )
	DRIVER( nss_actr )
	DRIVER( nss_con3 )
	DRIVER( nss_adam )
	DRIVER( nss_aten )
	DRIVER( nss_rob3 )
	DRIVER( nss_ncaa )
	DRIVER( nss_skin )
	DRIVER( nss_lwep )
	DRIVER( nss_smw )
	DRIVER( nss_fzer )
	DRIVER( nss_sten )

	/* SNES-based hacks */
	DRIVER( kinstb )        /* bootleg */
	DRIVER( ffight2b )      /* bootleg */
	DRIVER( sblast2b )      /* bootleg */
	DRIVER( iron )          /* bootleg */
	DRIVER( denseib )       /* bootleg */
	DRIVER( denseib2 )      /* bootleg */
	DRIVER( endless )       /* bootleg */
	DRIVER( endlessa )      /* bootleg */
	DRIVER( ffight3b )      /* bootleg */
	DRIVER( ffight3b2 )     /* bootleg */
	DRIVER( legendsb )      /* bootleg */
	DRIVER( rushbets )      /* bootleg */
	DRIVER( tmntmwb )       /* bootleg */
	DRIVER( issdxb )        /* bootleg */
	DRIVER( venom )         /* bootleg */
	DRIVER( piratdwb )
	DRIVER( wldgunsb )      /* bootleg */

	/* SNES bootlegs controlled by an MCS-51 */
	DRIVER( mk3snes )       /* bootleg */
	DRIVER( kinstsnes )     /* bootleg */

	/* Midway 8080 b/w games */
	DRIVER( seawolfo )
	DRIVER( seawolfa )
	DRIVER( gunfighto )
	DRIVER( roadrunm )
	DRIVER( spacwalk )
	DRIVER( einning )
	DRIVER( blueshrkmr )
	DRIVER( blueshrkmr2 )
	DRIVER( seawolf )	/* 596 [1976] */
	DRIVER( gunfight )	/* 597 [1975] */
	/* 603 - Top Gun [1976] */
	DRIVER( tornbase )	/* 605 [1976] */
	DRIVER( 280zzzap )	/* 610 [1976] */
	DRIVER( maze )		/* 611 [1976] */
	DRIVER( boothill )	/* 612 [1977] */
	DRIVER( checkmat )	/* 615 [1977] */
	DRIVER( desertgu )	/* 618 [1977] */
	DRIVER( dplay )		/* 619 [1977] */
	DRIVER( lagunar )	/* 622 [1977] */
	DRIVER( gmissile )	/* 623 [1977] */
	DRIVER( m4 )		/* 626 [1977] */
	DRIVER( clowns )	/* 630 [1978] */
	DRIVER( clowns1 )	/* 630 [1978] */
				/* 640 - Space Walk [1978] */
	DRIVER( shuffle )	/* 643 [1978] */
	DRIVER( dogpatch )	/* 644 [1977] */
	DRIVER( spcenctr )	/* 645 (c) 1980 Midway */
	DRIVER( phantom2 )	/* 652 [1979] */
	DRIVER( bowler )	/* 730 [1978] Midway */
	DRIVER( invaders )	/* 739 [1979] */
	DRIVER( blueshrk )	/* 742 [1978] */
	DRIVER( invad2ct )	/* 851 (c) 1980 Midway */
	DRIVER( invadpt2 )	/* 852 [1980] Taito */
	DRIVER( invaddlx )	/* 852 [1980] Midway */
	DRIVER( moonbase )	/* Zeta - Nichibutsu */
				/* 870 - Space Invaders Deluxe cocktail */
	DRIVER( searthin )
	DRIVER( searthina )
	DRIVER( invadrmr )
	DRIVER( spaceatt )
	DRIVER( spaceat2 )
	DRIVER( sinvzen )
	DRIVER( superinv )
	DRIVER( invasion )
	DRIVER( sstrangr )
	DRIVER( sstrangr2 )
	DRIVER( sinvemag )
	DRIVER( jspecter )
	DRIVER( jspecter2 )
	DRIVER( invrvnge )
	DRIVER( invrvngeb )
	DRIVER( invrvngedu )
	DRIVER( vortex )
	DRIVER( galxwars )
	DRIVER( galxwars2 )
	DRIVER( galxwarst )
	DRIVER( starw )
	DRIVER( lrescue )	/* LR  (c) 1979 Taito */
	DRIVER( grescue )	/* bootleg? */
	DRIVER( desterth )	/* bootleg */
	DRIVER( cosmicmo )	/* Universal */
	DRIVER( cosmicm2 )	/* Universal */
	DRIVER( rollingc )	/* Nichibutsu */
	DRIVER( ozmawars )	/* Shin Nihon Kikaku (SNK) */
	DRIVER( ozmawars2 )	/* Shin Nihon Kikaku (SNK) */
	DRIVER( solfight )	/* bootleg */
	DRIVER( spaceph )	/* Zilec Games */
	DRIVER( schaser )	/* RT  Taito */
	DRIVER( schasercv )	/* RT  Taito */
	DRIVER( lupin3 )	/* LP  (c) 1980 Taito */
	DRIVER( lupin3a )
	DRIVER( spclaser )
	DRIVER( laser )
	DRIVER( spcewarl )
	DRIVER( polaris )	/* PS  (c) 1980 Taito */
	DRIVER( polarisb )
	DRIVER( polarisa )	/* PS  (c) 1980 Taito */
	DRIVER( astropal )
	DRIVER( cane )
	DRIVER( orbite )
	DRIVER( galactic )
	DRIVER( skylove )
	DRIVER( ballbomb )	/* TN  (c) 1980 Taito */
	DRIVER( indianbt )	/* (c) 1980 Taito */
	DRIVER( steelwkr )	/* (c) 1980 Taito */
	DRIVER( m79amb )
	DRIVER( alieninvp2 )
	DRIVER( tst_invd )
	DRIVER( sitv )
	DRIVER( sicv )
	DRIVER( sisv )
	DRIVER( sisv2 )
	DRIVER( spacewr3 )
	DRIVER( invaderl )
	DRIVER( invader4 )
	DRIVER( yosakdon )
	DRIVER( yosakdona )
	DRIVER( spceking )
	DRIVER( spcewars )
	DRIVER( cosmo )		/* TDS+Mints */

	DRIVER( sspeedr )	/* 1979 Midway */

	/* Similar but with a M6800 instead of an 8080 */
	DRIVER( sflush ) /* (c)1979 Taito */

	/* Z80 with 8080bw like video and sprites */
	DRIVER( scyclone )	/* (c) 1980 Taito */

	/* Meadows S2650 games */
	DRIVER( lazercmd )	/* [1976?] */
	DRIVER( bbonk )		/* [1976?] */
	DRIVER( deadeye )	/* [1978?] */
	DRIVER( gypsyjug )	/* [1978?] */
	DRIVER( minferno )	/* [1978?] */
	DRIVER( medlanes )	/* [1977?] */

	/* CVS games */
	DRIVER( cosmos )	/* (c) 1981 Century */
	DRIVER( darkwar )	/* (c) 1981 Century */
	DRIVER( spacefrt )	/* (c) 1981 Century */
	DRIVER( 8ball )		/* (c) 1982 Century */
	DRIVER( 8ball1 )	/* (c) 1982 Century */
	DRIVER( logger )	/* (c) 1982 Century */
	DRIVER( dazzler )	/* (c) 1982 Century */
	DRIVER( diggerc )	/* (c) 1982 Century */
	DRIVER( wallst )	/* (c) 1982 Century */
	DRIVER( radarzon )	/* (c) 1982 Century */
	DRIVER( radarzon1 )	/* (c) 1982 Century */
	DRIVER( radarzont )	/* (c) 1982 Tuni Electro Service */
	DRIVER( outline )	/* (c) 1982 Century */
	DRIVER( goldbug )	/* (c) 1982 Century */
	DRIVER( heartatk )	/* (c) 1983 Century Electronics */
	DRIVER( hunchbak )	/* (c) 1983 Century */
	DRIVER( superbik )	/* (c) 1983 Century */
	DRIVER( raiders )	/* (c) 1983 Century Electronics UK */
	DRIVER( hero )		/* (c) 1983 Seatongrove (c) 1984 CVS */
	DRIVER( huncholy )	/* (c) 1984 Seatongrove (c) CVS */

	/* Zaccaria Hardware (similar to CVS) */
	DRIVER( quasar )	/* (c) 1980 Zelco Games Italy */
	DRIVER( quasara )	/* (c) 1980 Zelco Games Italy */

	/* Midway "Astrocade" games */
	DRIVER( seawolf2 )
	DRIVER( spacezap )	/* (c) 1980 */
	DRIVER( ebases )
	DRIVER( wow )		/* (c) 1980 */
	DRIVER( gorf )		/* (c) 1981 */
	DRIVER( gorfpgm1 )	/* (c) 1981 */
	DRIVER( robby )		/* (c) 1981 Bally Midway */
	DRIVER( demndrgn )	/* (c) 1982 Bally Midway */
	DRIVER( profpac )	/* (c) 1983 Bally Midway */

	/* Bally Midway MCR games */
	/* MCR1 */
	DRIVER( solarfox )	/* (c) 1981 */
	DRIVER( kick )		/* (c) 1981 */
	DRIVER( kickc )		/* bootleg? */
	/* MCR2 */
	DRIVER( shollow )	/* (c) 1981 */
	DRIVER( shollow2 )	/* (c) 1981 */
	DRIVER( tron )		/* (c) 1982 */
	DRIVER( tron2 )		/* (c) 1982 */
	DRIVER( tron3 )		/* (c) 1982 */
	DRIVER( tron4 )		/* (c) 1982 */
	DRIVER( kroozr )	/* (c) 1982 */
	DRIVER( domino )	/* (c) 1982 */
	DRIVER( wacko )		/* (c) 1982 */
	DRIVER( twotiger )	/* (c) 1984 */
	DRIVER( twotigerc )	/* (c) 1984 */
	/* MCR2 + MCR3 sprites */
	DRIVER( journey )	/* (c) 1983 */
	/* MCR3 */
	DRIVER( tapper )	/* (c) 1983 */
	DRIVER( tappera )	/* (c) 1983 */
	DRIVER( tapperg )	/* (c) 1983 */
	DRIVER( sutapper )	/* (c) 1983 */
	DRIVER( rbtapper )	/* (c) 1984 */
	DRIVER( timber )	/* (c) 1984 */
	DRIVER( dotron )	/* (c) 1983 */
	DRIVER( dotrona )	/* (c) 1983 */
	DRIVER( dotrone )	/* (c) 1983 */
	DRIVER( nflfoot )	/* (c) 1983 + laserdisk */
	DRIVER( demoderb )	/* (c) 1984 */
	DRIVER( demoderbc )	/* (c) 1984 */
	DRIVER( demoderm )	/* (c) 1984 */
	DRIVER( sarge )		/* (c) 1985 */
	DRIVER( rampage )	/* (c) 1986 */
	DRIVER( rampage2 )	/* (c) 1986 */
	DRIVER( powerdrv )	/* (c) 1986 */
	DRIVER( stargrds )	/* (c) 1987 */
	DRIVER( maxrpm )	/* (c) 1986 */
	DRIVER( spyhunt )	/* (c) 1983 */
	DRIVER( spyhuntp )	/* (c) 1983 Bally Midway (Playtronic license) */
	DRIVER( turbotag )	/* (c) 1985 */
	DRIVER( crater )	/* (c) 1984 */
	/* MCR 68000 */
	DRIVER( zwackery )	/* (c) 1984 */
	DRIVER( xenophob )	/* (c) 1987 */
	DRIVER( spyhunt2 )	/* (c) 1987 */
	DRIVER( spyhunt2a )	/* (c) 1987 */
	DRIVER( blasted )	/* (c) 1988 */
	DRIVER( archrivl )	/* (c) 1989 */
	DRIVER( archrivla )	/* (c) 1989 */
	DRIVER( trisport )	/* (c) 1989 */
	DRIVER( pigskin )	/* (c) 1990 */

	/* Bally / Sente games */
	DRIVER( sentetst )
	DRIVER( cshift )	/* (c) 1984 */
	DRIVER( gghost )	/* (c) 1984 */
	DRIVER( teamht )
	DRIVER( hattrick )	/* (c) 1984 */
	DRIVER( otwalls )	/* (c) 1984 */
	DRIVER( snakepit )	/* (c) 1984 */
	DRIVER( snakjack )	/* (c) 1984 */
	DRIVER( stocker )	/* (c) 1984 */
	DRIVER( triviag1 )	/* (c) 1984 */
	DRIVER( triviag2 )	/* (c) 1984 */
	DRIVER( triviasp )	/* (c) 1984 */
	DRIVER( triviayp )	/* (c) 1984 */
	DRIVER( triviabb )	/* (c) 1984 */
	DRIVER( triviaes )	/* (c) 1984 */
	DRIVER( gimeabrk )	/* (c) 1985 */
	DRIVER( minigolf )	/* (c) 1985 */
	DRIVER( minigolfb )	/* (c) 1985 */
	DRIVER( toggle )	/* (c) 1985 */
	DRIVER( nametune )	/* (c) 1986 */
	DRIVER( nstocker )	/* (c) 1986 */
	DRIVER( sfootbal )	/* (c) 1986 */
	DRIVER( spiker )	/* (c) 1986 */
	DRIVER( spikera )	/* (c) 1986 */
	DRIVER( stompin )	/* (c) 1986 */
	DRIVER( rescraid )	/* (c) 1987 */
	DRIVER( rescraida )	/* (c) 1987 */
	DRIVER( grudge )
	DRIVER( grudgep )
	DRIVER( shrike )	/* (c) 1987 */
	DRIVER( gridlee )	/* [1983 Videa] prototype - no copyright notice */

	/* Irem games */
	/* trivia: IREM means "International Rental Electronics Machines" */
	DRIVER( andromed )
	DRIVER( ipminvad )	/* M10 no copyright notice */
	DRIVER( skychut )	/* Irem [1980] */
	DRIVER( spacbeam )	/* M15 no copyright notice */
	DRIVER( greenber )	/* Irem */
	DRIVER( headoni )	/* Irem no copyright notice */

	DRIVER( panther )	/* (c) 1981 */
	DRIVER( redalert )	/* (c) 1981 + "GDI presents" */
	DRIVER( demoneye )	/* (c) 1981 */
	DRIVER( olibochu )	/* M47 (c) 1981 + "GDI presents" */
	DRIVER( mpatrol )	/* M52 (c) 1982 */
	DRIVER( alpha1v )
	DRIVER( mpatrolw )	/* M52 (c) 1982 + Williams license */
	DRIVER( troangel )	/* (c) 1983 */
	DRIVER( 10yard )	/* (c) 1983 */
	DRIVER( 10yardj )	/* (c) 1983 */
	DRIVER( vs10yard )	/* (c) 1983/1984 */
	DRIVER( vs10yardj )	/* (c) 1983/1984 */
	DRIVER( travrusa )	/* (c) 1983 */
	DRIVER( motorace )	/* (c) 1983 Williams license */
	DRIVER( shtrider )	/* (c) 1984 Seibu Kaihatsu */
	DRIVER( shtridera )	/* (c) 1984 Seibu Kaihatsu */
	DRIVER( wilytowr )	/* M63 (c) 1984 */
	DRIVER( atomboya )	/* M63 (c) 1985 Irem + Memetron license */
	DRIVER( fghtbskt )	/* (c) 1984 Paradise Co. Ltd. */
	/* M62 */
	DRIVER( bkungfu )
	DRIVER( kungfum )	/* (c) 1984 */
	DRIVER( kungfumd )	/* (c) 1984 + Data East license */
	DRIVER( spartanx )	/* (c) 1984 (Japan) */
	DRIVER( kungfub )	/* bootleg */
	DRIVER( kungfub2 )	/* bootleg */
	DRIVER( battroad )	/* (c) 1984 */
	DRIVER( ldrun )		/* (c) 1984 licensed from Broderbund */
	DRIVER( ldruna )	/* (c) 1984 licensed from Broderbund */
	DRIVER( ldrun2 )	/* (c) 1984 licensed from Broderbund */
	DRIVER( ldrun3 )	/* (c) 1985 licensed from Broderbund */
	DRIVER( ldrun3j )	/* (c) 1985 licensed from Broderbund */
	DRIVER( ldrun4 )	/* (c) 1986 licensed from Broderbund */
	DRIVER( lotlot )	/* (c) 1985 licensed from Tokuma Shoten */
	DRIVER( kidniki )	/* (c) 1986 + Data East USA license */
	DRIVER( kidnikiu )	/* (c) 1986 + Data East USA license */
	DRIVER( yanchamr )	/* (c) 1986 (Japan) */
	DRIVER( lithero )	/* bootleg */
	DRIVER( spelunkr )	/* (c) 1985 licensed from Broderbund */
	DRIVER( spelunkrj )	/* (c) 1985 licensed from Broderbund */
	DRIVER( spelunk2 )	/* (c) 1986 licensed from Broderbund */
	DRIVER( horizon )	/* (c) 1985 */
	DRIVER( youjyudn )	/* (c) 1986 (Japan) */

	DRIVER( vigilant )	/* (c) 1988 (World) */
	DRIVER( vigilantbl )	/* (c) 1988 (World) */
	DRIVER( vigilanto )	/* (c) 1988 (US) */
	DRIVER( vigilantd )	/* (c) 1988 (Japan) */
	DRIVER( kikcubic )	/* (c) 1988 (Japan) */
	DRIVER( kikcubicb )	/* bootleg */
	DRIVER( buccanrs )	/* (c) 1989 Duintronic */
	DRIVER( buccanrsa )	/* (c) 1989 Duintronic */
	DRIVER( bowmen )
	/* M72 (and derivatives) */
	DRIVER( rtype )		/* (c) 1987 (World) */
	DRIVER( rtypej )	/* (c) 1987 (Japan) */
	DRIVER( rtypejp )	/* (c) 1987 (Japan prototype) */
	DRIVER( rtypeu )	/* (c) 1987 + Nintendo USA license (US) */
	DRIVER( bchopper )	/* (c) 1987 (World) */
	DRIVER( mrheli )	/* (c) 1987 (Japan) */
	DRIVER( nspirit )	/* (c) 1988 (World) */
	DRIVER( nspiritj )	/* (c) 1988 (Japan) */
	DRIVER( imgfight )	/* (c) 1988 (World) */
	DRIVER( imgfightj )	/* (c) 1988 (Japan) */
	DRIVER( loht )		/* (c) 1989 (World) */
	DRIVER( xmultipl )	/* (c) 1989 (World, M81) */
	DRIVER( xmultiplm72 )	/* (c) 1989 (Japan, M72) */
	DRIVER( dbreed )	/* (c) 1989 (World, M81) */
	DRIVER( dbreedm72 )	/* (c) 1989 (World, M72) */
	DRIVER( rtype2 )	/* (c) 1989 (World) */
	DRIVER( rtype2j )	/* (c) 1989 (Japan) */
	DRIVER( majtitle )	/* (c) 1990 (World) */
	DRIVER( majtitlej )	/* (c) 1990 (Japan) */
	DRIVER( hharry )	/* (c) 1990 (World, M81) */
	DRIVER( hharryu )	/* (c) 1990 Irem America (US, M84) */
	DRIVER( dkgensan )	/* (c) 1990 (Japan, M84) */
	DRIVER( dkgensanm72 )	/* (c) 1990 (Japan, M72) */
	DRIVER( poundfor )	/* (c) 1990 (World) */
	DRIVER( poundforu )	/* (c) 1990 Irem America (US) */
	DRIVER( airduel )	/* (c) 1990 (World, M82) */
	DRIVER( airdueljm72 )	/* (c) 1990 (Japan, M72) */
	DRIVER( cosmccop )	/* (c) 1991 (World) */
	DRIVER( gallopm72 )	/* (c) 1991 (Japan, M72) */
	DRIVER( ltswords )	/* (c) 1991 (World) */
	DRIVER( kengo )		/* (c) 1991 (World) */
	/* not M72, but same sound hardware */
	DRIVER( sichuan2 )	/* (c) 1989 Tamtex */
	DRIVER( sichuan2a )	/* (c) 1989 Tamtex */
	DRIVER( shisen )	/* (c) 1989 Tamtex */
	DRIVER( shisena )	/* (c) 1989 Tamtex */
	DRIVER( matchit )	/* (c) 1989 Tamtex */
	DRIVER( matchitb )	/* (c) 1989 Tamtex */
	/* M90 */
	DRIVER( hasamu )	/* (c) 1991 Irem (Japan) */
	DRIVER( dynablst )	/* (c) 1991 Irem (World) */
	DRIVER( dynablstb )	/* bootleg */
	DRIVER( bombrman )	/* (c) 1991 Irem (Japan) */
	DRIVER( atompunk )	/* (c) 1991 Irem America (licensed from Hudson Soft) */
	DRIVER( dicegame )	/* (c) 1991 Bootleg */
	/* M97 */
	DRIVER( bbmanw )	/* (c) 1992 Irem (World) */
	DRIVER( bbmanwj )	/* (c) 1992 Irem (Japan) */
	DRIVER( bbmanwja )	/* (c) 1992 Irem (Japan) */
	DRIVER( bomblord )	/* bootleg */
	DRIVER( newapunk )	/* (c) 1992 Irem America (US) */
	DRIVER( quizf1 )	/* (c) 1992 Irem (Japan) */
	DRIVER( riskchal )	/* (c) 1993 Irem */
	DRIVER( gussun )	/* (c) 1993 Irem (Japan) */
	DRIVER( matchit2 )	/* (c) 1993 Tamtex */
	DRIVER( shisen2 )	/* (c) 1993 Tamtex */
	/* M92 */
	DRIVER( gunforce )	/* (c) 1991 Irem (World) */
	DRIVER( gunforceu )	/* (c) 1991 Irem America (US) */
	DRIVER( gunforcej )	/* (c) 1991 Irem (Japan) */
	DRIVER( bmaster )	/* (c) 1991 Irem */
	DRIVER( lethalth )	/* (c) 1991 Irem (World) */
	DRIVER( thndblst )	/* (c) 1991 Irem (Japan) */
	DRIVER( uccops )	/* (c) 1992 Irem (World) */
	DRIVER( uccopsar )	/* (c) 1992 Irem (Alpha Renewal Version) */
	DRIVER( uccopsj )	/* (c) 1992 Irem (Japan) */
	DRIVER( mysticri )	/* (c) 1992 Irem (World) */
	DRIVER( gunhohki )	/* (c) 1992 Irem (Japan) */
	DRIVER( majtitl2 )	/* (c) 1992 Irem (World) */
	DRIVER( skingame )	/* (c) 1992 Irem America (US) */
	DRIVER( skingame2 )	/* (c) 1992 Irem America (US) */
	DRIVER( hook )		/* (c) 1992 Irem (World) */
	DRIVER( hooku )		/* (c) 1992 Irem America (US) */
	DRIVER( hookj )		/* (c) 1992 Irem (Japan) */
	DRIVER( rtypeleo )	/* (c) 1992 Irem (World) */
	DRIVER( rtypeleoj )	/* (c) 1992 Irem (Japan) */
	DRIVER( inthunt )	/* (c) 1993 Irem (World) */
	DRIVER( inthuntu )	/* (c) 1993 Irem (US) */
	DRIVER( kaiteids )	/* (c) 1993 Irem (Japan) */
	DRIVER( nbbatman )	/* (c) 1993 Irem America (US) */
	DRIVER( nbbatmanu )	/* (c) 1993 Irem America (US) */
	DRIVER( leaguemn )	/* (c) 1993 Irem (Japan) */
	DRIVER( ssoldier )	/* (c) 1993 Irem America (US) */
	DRIVER( psoldier )	/* (c) 1993 Irem (Japan) */
	DRIVER( dsoccr94j )	/* (c) 1994 Irem (Japan) */
	DRIVER( gunforc2 )	/* (c) 1994 Irem */
	DRIVER( geostorm )	/* (c) 1994 Irem (Japan) */
	/* M107 */
	DRIVER( airass )	/* (c) 1993 Irem (World) */
	DRIVER( firebarr )	/* (c) 1993 Irem (Japan) */
	DRIVER( dsoccr94 )	/* (c) 1994 Irem (Data East Corporation license) */
	DRIVER( wpksoc )	/* (c) 1995 Jaleco */

	/* Gottlieb/Mylstar games (Gottlieb became Mylstar in 1983) */
	DRIVER( reactor )	/* GV-100 (c) 1982 Gottlieb */
	DRIVER( mplanets )	/* GV-102 (c) 1983 Gottlieb */
	DRIVER( mplanetsuk )	/* GV-102 (c) 1983 Gottlieb */
	DRIVER( qbert )		/* GV-103 (c) 1982 Gottlieb */
	DRIVER( qberta )	/* GV-103 (c) 1982 Gottlieb */
	DRIVER( qbertj )	/* GV-103 (c) 1982 Gottlieb + Konami license */
	DRIVER( myqbert )	/* GV-103?(c) 1982 Gottlieb */
	DRIVER( qberttst )	/* GV-103 (c) 1982 Gottlieb */
	DRIVER( qbtrktst )	/* GV-103 (c) 1982 Gottlieb */
	DRIVER( insector )	/* GV-??? (c) 1982 Gottlieb - never released */
	DRIVER( tylz )		/* GV-??? (c) 1982 Gottlieb - never released */
	DRIVER( argusg )	/* GV-??? (c) 1982 Gottlieb - never released */
	DRIVER( krull )		/* GV-105 (c) 1983 Gottlieb */
	DRIVER( kngtmare )	/* GV-??? (c) 1983 Gottlieb - never released */
	DRIVER( sqbert )	/* GV-??? (c) 1983 Mylstar - never released */
	DRIVER( mach3 )		/* GV-109 (c) 1983 Mylstar */
	DRIVER( cobram3 )	/* (c) 1984 Data East */
	DRIVER( cobram3a )	/* (c) 1984 Data East */
	DRIVER( usvsthem )	/* GV-??? (c) 198? Mylstar */
	DRIVER( 3stooges )	/* GV-113 (c) 1984 Mylstar */
	DRIVER( qbertqub )	/* GV-119 (c) 1983 Mylstar */
	DRIVER( screwloo )	/* GV-123 (c) 1983 Mylstar - never released */
	DRIVER( curvebal )	/* GV-134 (c) 1984 Mylstar */
	DRIVER( vidvince )	/* GV-??? (c) 1984 Mylstar - never released  */
	DRIVER( wizwarz )	/* GV-??? (c) 1984 Mylstar - never released */

	/* Taito "Qix hardware" games */
	DRIVER( qix )		/* LK  (c) 1981 Taito America Corporation */
	DRIVER( qixo )		/* LK  (c) 1981 Taito America Corporation */
	DRIVER( qixb )		/* LK  (c) 1981 Taito America Corporation */
	DRIVER( qix2 )		/* ??  (c) 1981 Taito America Corporation */
	DRIVER( sdungeon )	/* SD  (c) 1981 Taito America Corporation */
	DRIVER( elecyoyo )	/* YY  (c) 1982 Taito America Corporation */
	DRIVER( elecyoyoa )	/* YY  (c) 1982 Taito America Corporation */
	DRIVER( kram )		/* KS  (c) 1982 Taito America Corporation */
	DRIVER( krama )		/* KS  (c) 1982 Taito America Corporation */
	DRIVER( krame )
	DRIVER( zookeep )	/* ZA  (c) 1982 Taito America Corporation */
	DRIVER( zookeep2 )	/* ZA  (c) 1982 Taito America Corporation */
	DRIVER( zookeep3 )	/* ZA  (c) 1982 Taito America Corporation */
	DRIVER( slither )	/* (c) 1982 Century II */
	DRIVER( slithera )	/* (c) 1982 Century II */
	DRIVER( complexx )	/* CX  (c) 1984 Taito America Corporation */

	/* Taito SJ System games */
	DRIVER( spaceskr )	/* EB  (c) 1981 Taito Corporation */
	DRIVER( spacecr )	/* CG  (c) 1981 Taito Corporation */
	DRIVER( junglek )	/* KN  (c) 1982 Taito Corporation */
	DRIVER( junglekas )	/* KN  (c) 1982 Taito Corporation */
	DRIVER( junglekj2 )	/* KN  (c) 1982 Taito Corporation */
	DRIVER( junglekj2a )	/* KN  (c) 1982 Taito Corporation */
	DRIVER( jungleh )	/* KN  (c) 1982 Taito America Corporation */
	DRIVER( junglehbr )	/* KN  (c) 1982 Taito do Brasil */
	DRIVER( piratpet )	/* KN  (c) 1982 Taito America Corporation */
	DRIVER( jungleby )	/* bootleg */
	DRIVER( alpine )	/* RH  (c) 1982 Taito Corporation */
	DRIVER( alpinea )	/* RH  (c) 1982 Taito Corporation */
	DRIVER( adcanoe )	/* ??  (c) 1982 Taito */
	DRIVER( timetunl )	/* UN  (c) 1982 Taito Corporation */
	DRIVER( wwestern )	/* WW  (c) 1982 Taito Corporation */
	DRIVER( wwestern1 )	/* WW  (c) 1982 Taito Corporation */
	DRIVER( frontlin )	/* AA1 (c) 1982 Taito Corporation */
	DRIVER( frontlina )	/* FL  (c) 1982 Taito Corporation */
	DRIVER( elevator )	/* BA3 (c) 1983 Taito Corporation */
	DRIVER( elevatora )	/* EA  (c) 1983 Taito Corporation */
	DRIVER( elevatorb )	/* bootleg */
	DRIVER( tinstar )	/* A10 (c) 1983 Taito Corporation */
	DRIVER( tinstara )	/* TS  (c) 1983 Taito Corporation */
	DRIVER( waterski )	/* A03 (c) 1983 Taito Corporation */
	DRIVER( bioatack )	/* AA8 (c) 1983 Taito Corporation + Fox Video Games license */
	DRIVER( hwrace )	/* AC4 (c) 1983 Taito Corporation */
	DRIVER( sfposeid )	/* A14 (c) 1984 Taito Corporation */
	DRIVER( kikstart )	/* A20 (c) 1984 Taito Corporation */

	/* other Taito games */
	DRIVER( fgoal )		/*     (c) 1979 Taito Corporation */
	DRIVER( fgoala )	/*     (c) 1979 Taito Corporation */
	DRIVER( crbaloon )	/* CL  (c) 1980 Taito Corporation */
	DRIVER( crbaloon2 )	/* CL  (c) 1980 Taito Corporation */
	DRIVER( sbowling )	/* KB  (c) 1982 Taito Corporation */
	DRIVER( grchamp )	/* GM  (c) 1981 Taito Corporation */
	DRIVER( marinedt )	/* ??? (c) 1981 Taito Corporation */
	DRIVER( changela )	/* ??? (c) 1983 Taito Corporation */
	DRIVER( fspiderb )	/* bootleg */
	DRIVER( jollyjgr )	/* KD  (c) 1982 Taito Corporation */
	DRIVER( bking )		/* DM  (c) 1982 Taito Corporation */
	DRIVER( bking2 )	/* AD6 (c) 1983 Taito Corporation */
	DRIVER( bking3 )	/* A24 (c) 1984 Taito Corporation */
	DRIVER( chaknpop )	/* A04 (c) 1983 Taito Corporation */
	DRIVER( josvolly )	/* ??? (c) 1983 Taito Corporation */
	DRIVER( gsword )	/* ??? (c) 1984 Taito Corporation */
	DRIVER( gsword2 )	/* ??? (c) 1984 Taito Corporation */
	DRIVER( cyclemb )	/* ??? (c) 1984 Taito Corporation */
	DRIVER( pitnrun )	/* ??? (c) 1984 Taito Corporation */
	DRIVER( pitnruna )	/* ??? (c) 1984 Taito Corporation */
	DRIVER( lkage )		/* A54 (c) 1984 Taito Corporation */
	DRIVER( lkagea )	/* A54 (c) 1984 Taito Corporation */
	DRIVER( lkagebl1 )	/* bootleg */
	DRIVER( lkagebl2 )	/* bootleg */
	DRIVER( lkagebl3 )	/* bootleg */
	DRIVER( bygone )	/* A53 (c) 1985 Taito Corporation (prototype) */
	DRIVER( msisaac )	/* A34 (c) 1985 Taito Corporation */
	DRIVER( retofinv )	/* A37 (c) 1985 Taito Corporation */
	DRIVER( retofinvb )	/* A37 (c) 1985 Taito Corporation */
	DRIVER( retofinvb1 )	/* bootleg */
	DRIVER( retofinvb2 )	/* bootleg */
	DRIVER( fightrol )	/* (c) 1983 Taito */
	DRIVER( rollace )	/* (c) 1983 Williams */
	DRIVER( rollace2 )	/* (c) 1983 Williams */
	DRIVER( vsgongf )	/* (c) 1984 Kaneko */
	DRIVER( ringfgt )	/* (c) 1984 Taito */
	DRIVER( ringfgta )	/* (c) 1984 Taito */
	DRIVER( fieldday )	/* A23 (c) 1984 Taito */
	DRIVER( undoukai )	/* A17 (c) 1984 Taito */
	DRIVER( 40love )	/* A30 (c) 1984 Taito */
	DRIVER( tsamurai )	/* A35 (c) 1985 Taito */
	DRIVER( tsamuraia )	/* A35 (c) 1985 Taito */
	DRIVER( tsamuraih )	/* bootleg */
	DRIVER( ladymstr )	/* A49 (c) 1985 Taito */
	DRIVER( ladymstra )	/* A49 (c) 1985 Taito */
	DRIVER( nunchaku )	/* ??? (c) 1985 Taito */
	DRIVER( yamagchi )	/* A38 (c) 1985 Taito */
	DRIVER( m660 )		/* ??? (c) 1986 Taito America Corporation */
	DRIVER( m660j )		/* ??? (c) 1986 Taito Corporation (Japan) */
	DRIVER( m660b )		/* bootleg */
	DRIVER( alphaxz )	/* ??? (c) 1986 Ed/Wood Place */
	DRIVER( the26thz )	/* A72 (c) 1986 Ed/Taito */
	DRIVER( buggychl )	/* A22 (c) 1984 Taito Corporation */
	DRIVER( buggychlt )	/* A22 (c) 1984 Taito Corporation + Tefri license */
	DRIVER( spdheat )
	DRIVER( spdheatj )
	DRIVER( ssrj )		/* A40 (c) 1985 Taito Corporation */
	DRIVER( bigevglf )	/* A67 (c) 1986 Taito America Corporation (US) */
	DRIVER( flstory )	/* A45 (c) 1985 Taito Corporation */
	DRIVER( flstoryo )	/* A45 (c) 1985 Taito Corporation (Japan) */
	DRIVER( onna34ro )	/* A52 (c) 1985 Taito Corporation (Japan) */
	DRIVER( onna34roa )	/* A52 (c) 1985 Taito Corporation (Japan) */
	DRIVER( victnine )	/* A16 (c) 1985 Taito Corporation (Japan) */
	DRIVER( rumba )		/* A23 (c) 1985 Taito Corporation (Japan) */
	DRIVER( gladiatr )	/* QB  (c) 1986 Taito America Corporation (US) */
	DRIVER( ogonsiro )	/* QB  (c) 1986 Taito Corporation (Japan) */
	DRIVER( greatgur )	/* QB  (c) 1986 Taito Corporation (Japan?) */
	DRIVER( ppking )
	DRIVER( wyvernf0 )	/* A39 (c) 1985 Taito Corporation */
	DRIVER( wyvernf0a )
	DRIVER( nycaptor )	/* A50 (c) 1985 Taito Corporation */
	DRIVER( cyclshtg )	/* A97 (c) 1986 Taito Corporation */
	DRIVER( bronx )		/* bootleg */
	DRIVER( colt )		/* bootleg */
	DRIVER( skydest )	/* ??? (c) 1985 Taito Corporation */
	DRIVER( ksayakyu )	/* ??? (c) 1985 Taito Corporation */
	DRIVER( benberob )	/* A26 */
	DRIVER( halleysc )	/* A62 (c) 1986 Taito America Corporation + Coin It (US) */
	DRIVER( halleyscja )	/* A62 (c) 1986 Taito Corporation (Japan) */
	DRIVER( halleyscj )	/* A62 (c) 1986 Taito Corporation (Japan) */
	DRIVER( lsasquad )	/* A64 (c) 1986 Taito Corporation / Taito America (dip switch) */
	DRIVER( storming )	/* A64 (c) 1986 Taito Corporation */
	DRIVER( daikaiju )      /* A65 (c) 1986 Taito Corporation */
	DRIVER( tokio )		/* A71 1986 */
	DRIVER( tokioo )	/* A71 1986 */
	DRIVER( tokiou )	/* A71 1986 */
	DRIVER( tokiob )	/* bootleg */
	DRIVER( bublbobl )	/* A78 (c) 1986 Taito Corporation */
	DRIVER( bublbobl1 )	/* A78 (c) 1986 Taito Corporation */
	DRIVER( bublboblr )	/* A78 (c) 1986 Taito America Corporation + Romstar license */
	DRIVER( bublboblr1 )	/* A78 (c) 1986 Taito America Corporation + Romstar license */
	DRIVER( boblbobl )	/* bootleg */
	DRIVER( sboblboblb )	/* bootleg */
        DRIVER( bublboblu )	/* bootleg */
	DRIVER( bublboblu2 )
        DRIVER( bublcave )	/* bootleg */
	DRIVER( missb2 )	/* bootleg on enhanced hardware */
	DRIVER( kikikai )	/* A85 (c) 1986 Taito Corporation */
	DRIVER( knightb )	/* bootleg */
	DRIVER( kicknrun )	/* A87 (c) 1986 Taito Corporation */
	DRIVER( mexico86 )	/* bootleg (Micro Research) */
	DRIVER( darius )	/* A96 (c) 1986 Taito Corporation Japan (World) */
	DRIVER( dariusj )	/* A96 (c) 1986 Taito Corporation (Japan) */
	DRIVER( dariuso )	/* A96 (c) 1986 Taito Corporation (Japan) */
	DRIVER( dariuse )	/* A96 (c) 1986 Taito Corporation (Japan) */
	DRIVER( rastan )	/* B04 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( rastana )	/* B04 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( rastanu )	/* B04 (c) 1987 Taito America Corporation (US) */
	DRIVER( rastanub )	/* B04 (c) 1987 Taito America Corporation (US) */
	DRIVER( rastsagab )	/* B04 (c) 1987 Taito Corporation (Japan)*/
	DRIVER( topspeed )	/* B14 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( topspeedu )	/* B14 (c) 1987 Taito America Corporation (US) */
	DRIVER( fullthrl )	/* B14 (c) 1987 Taito Corporation (Japan) */
	DRIVER( opwolf )	/* B20 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( opwolfa )	/* B20 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( opwolfj )	/* B20 (c) 1987 Taito Corporation (Japan) */
	DRIVER( opwolfjsc )	/* B20 (c) 1987 Taito Corporation (Japan) */
	DRIVER( opwolfu )	/* B20 (c) 1987 Taito America Corporation (US) */
	DRIVER( opwolfb )	/* bootleg */
	DRIVER( opwolfp )	/* prototype */
	DRIVER( othunder )	/* B67 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( othundero )	/* B67 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( othunderu )	/* B67 (c) 1988 Taito America Corporation (US) */
	DRIVER( othunderua )	/* B67 (c) 1988 Taito America Corporation (US) */
	DRIVER( othunderj )	/* B67 (c) 1988 Taito Corporation (Japan) */
	DRIVER( rbisland )	/* B22 (c) 1987 Taito Corporation */
	DRIVER( rbislando )	/* B22 (c) 1987 Taito Corporation */
	DRIVER( rbislande )	/* B39 (c) 1988 Taito Corporation */
	DRIVER( jumping )	/* bootleg */
	DRIVER( arkanoid )	/* A75 (c) 1986 Taito Corporation Japan (World) */
	DRIVER( arkanoidu )	/* A75 (c) 1986 Taito America Corporation + Romstar license (US) */
	DRIVER( arkanoiduo )	/* A75 (c) 1986 Taito America Corporation + Romstar license (US) */
	DRIVER( arkanoidja )	/* A75 (c) 1986 Taito Corporation (Japan) */
	DRIVER( arkanoidjbl )	/* bootleg */
	DRIVER( arkgcbl )	/* bootleg */
	DRIVER( akgcdx )
	DRIVER( paddle2 )	/* bootleg */
	DRIVER( arktayt2 )	/* bootleg */
	DRIVER( arkblock )	/* bootleg */
	DRIVER( arkbloc2 )	/* bootleg */
	DRIVER( arkangc )	/* bootleg */
	DRIVER( arkatour )	/* ??? (c) 1987 Taito America Corporation + Romstar license (US) */
	DRIVER( cruisin5 )	/* (c) 2023 Abyss */
	DRIVER( brixian )
	DRIVER( tetrsark )	/* ??? (c) D.R.Korea */
	DRIVER( sqix )		/* B03 1987 */
	DRIVER( sqixr1 )	/* B03 1987 */
	DRIVER( sqixr0 )	/* B03 1987 */
	DRIVER( sqixu )		/* B03 1987 */
	DRIVER( sqixb1 )	/* bootleg? but (c) 1987 */
	DRIVER( sqixb2 )	/* bootleg? but (c) 1987 */
	DRIVER( perestro )	/* (c) 1994 Promat */
	DRIVER( perestrof )	/* (c) 1993 Promat / Fuuki */
	DRIVER( pbillian )	/* (c) 1986 Taito */
	DRIVER( pbillianb )	/* bootleg */
	DRIVER( hotsmash )	/* B18 (c) 1987 Taito */
	DRIVER( exzisus )	/* B23 (c) 1987 Taito Corporation (Japan) */
	DRIVER( exzisusa )	/* B23 (c) 1987 Taito Corporation (Japan) */
	DRIVER( minivadr )	/* D26 cabinet test board */
	DRIVER( volfied )	/* C04 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( volfiedu )	/* C04 (c) 1989 Taito America Corporation (US) */
	DRIVER( volfiedj )	/* C04 (c) 1989 Taito Corporation (Japan) */
	DRIVER( volfiedo )	/* C04 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( volfieduo )	/* C04 (c) 1989 Taito America Corporation (US) */
	DRIVER( volfiedjo )	/* C04 (c) 1989 Taito Corporation (Japan) */
	DRIVER( bonzeadv )	/* B41 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( bonzeadvo )	/* B41 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( bonzeadvu )	/* B41 (c) 1988 Taito America Corporation (US) */
	DRIVER( jigkmgri )	/* B41 (c) 1988 Taito Corporation (Japan)*/
	DRIVER( jigkmgria )	/* B41 (c) 1988 Taito Corporation (Japan)*/
	DRIVER( bonzeadvp )	/* prototype */
	DRIVER( bonzeadvp2 )	/* prototype */
	DRIVER( asuka )		/* B68 (c) 1988 Taito Corporation (Japan) */
	DRIVER( mofflott )	/* C17 (c) 1989 Taito Corporation (Japan) */
	DRIVER( cadash )	/* C21 (c) 1989 Taito Corporation Japan */
	DRIVER( cadashj1 )	/* C21 (c) 1989 Taito Corporation */
	DRIVER( cadashu )	/* C21 (c) 1989 Taito America Corporation */
	DRIVER( cadashi )	/* C21 (c) 1989 Taito Corporation Japan */
	DRIVER( cadashf )	/* C21 (c) 1989 Taito Corporation Japan */
	DRIVER( galmedes )	/* (c) 1992 Visco (Japan) */
	DRIVER( earthjkr )	/* (c) 1993 Visco (Japan) */
	DRIVER( eto )		/* (c) 1994 Visco (Japan) */
	DRIVER( wgp )		/* C32 (c) 1989 Taito America Corporation (US) */
	DRIVER( wgpu )		/* C32 (c) 1989 Taito America Corporation (US) */
	DRIVER( wgpj )		/* C32 (c) 1989 Taito Corporation (Japan) */
	DRIVER( wgpjoy )	/* C32 (c) 1989 Taito Corporation (Japan) */
	DRIVER( wgpjoya )	/* C32 (c) 1989 Taito Corporation (Japan) */
	DRIVER( wgp2 )		/* C73 (c) 1990 Taito Corporation (Japan) */
	DRIVER( wgp2j )		/* C73 (c) 1990 Taito Corporation (Japan) */
	DRIVER( slapshot )	/* D71 (c) 1994 Taito Corporation (Japan) */
	DRIVER( slapshotj )	/* D71 (c) 1994 Taito Corporation (Japan) */
	DRIVER( opwolf3 )	/* D74 (c) 1994 Taito */
	DRIVER( opwolf3u )	/* D74 (c) 1994 Taito */
	DRIVER( scessjoe )	/* ??? (c) 1990 Wave / Taito */
	DRIVER( ashnojoe )	/* ??? (c) 1990 Wave / Taito */


	/* Taito multi-screen games */
	DRIVER( ninjaw )	/* B31 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( ninjawj )	/* B31 (c) 1987 Taito Corporation (Japan) */
	DRIVER( darius2 )	/* C07 (c) 1989 Taito Corporation (Japan) */
	DRIVER( darius2d )	/* C07 (c) 1989 Taito Corporation (Japan) */
	DRIVER( darius2do )	/* C07 (c) 1989 Taito Corporation (Japan) */
	DRIVER( warriorb )	/* D24 (c) 1991 Taito Corporation (Japan) */

	/* Taito "X"-system games */
	DRIVER( superman )	/* B61 (c) 1988 Taito Corporation */
	DRIVER( supermanu )	/* B61 (c) 1988 Taito Corporation */
	DRIVER( supermanj )	/* B61 (c) 1988 Taito Corporation */
	DRIVER( twinhawk )	/* B87 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( twinhawku )	/* B87 (c) 1989 Taito America Corporation (US) */
	DRIVER( daisenpu )	/* B87 (c) 1989 Taito Corporation (Japan) */
	DRIVER( gigandes )	/* (c) 1989 East Technology */
	DRIVER( gigandesa )	/* (c) 1989 East Technology */
	DRIVER( kyustrkr )	/* (c) 1989 East Technology */
	DRIVER( ballbros )	/* no copyright notice */

	/* Taito "tnzs" (Seta) hardware */
	DRIVER( jpopnics )
	DRIVER( plumppop )	/* A98 (c) 1987 Taito Corporation (Japan) */
	DRIVER( extrmatn )	/* B06 (c) 1987 World Games */
	DRIVER( extrmatnu )	/* B06 (c) 1987 World Games */
	DRIVER( arknoid2 )	/* B08 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( arknoid2u )	/* B08 (c) 1987 Taito America Corporation + Romstar license (US) */
	DRIVER( arknoid2j )	/* B08 (c) 1987 Taito Corporation (Japan) */
	DRIVER( drtoppel )	/* B19 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( drtoppelu )	/* B19 (c) 1987 Taito Corporation (US) */
	DRIVER( drtoppelj )	/* B19 (c) 1987 Taito Corporation (Japan) */
	DRIVER( kageki )	/* B35 (c) 1988 Taito America Corporation + Romstar license (US) */
	DRIVER( kagekiu )	/* B35 (c) 1988 Taito America Corporation + Romstar license (US) */
	DRIVER( kagekij )	/* B35 (c) 1988 Taito Corporation (Japan) */
	DRIVER( kagekih )	/* B35 (c) 1992 (hack?) */
	DRIVER( chukatai )	/* B44 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( chukataiu )	/* B44 (c) 1988 Taito Corporation (US) */
	DRIVER( chukataij )	/* B44 (c) 1988 Taito Corporation (Japan) */
	DRIVER( kabukiz )	/* B50 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( kabukizj )	/* B50 (c) 1988 Taito Corporation (Japan) */
	DRIVER( tnzs )		/* B53 (c) 1988 Taito Corporation Japan (World) (new logo) */
	DRIVER( tnzsjo )	/* B53 (c) 1988 Taito Corporation (Japan) (new logo) */
	DRIVER( tnzsop )	/* B53?(c) 1988 Taito Corporation Japan (World) (old logo) */
	DRIVER( insectx )	/* B97 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( champbwl )	/* (c)1989 Romstar.  not Taito, but the same Seta video chips */

	/* Taito L-System games */
	DRIVER( raimais )	/* B36 (c) 1988 Taito Corporation (Japan) */
	DRIVER( raimaisj )	/* B36 (c) 1988 Taito Corporation */
	DRIVER( kurikint )	/* B42 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( kurikintu )	/* B42 (c) 1988 Taito America Corporation (US) */
	DRIVER( kurikintj )	/* B42 (c) 1988 Taito Corporation (Japan) */
	DRIVER( kurikinta )	/* B42 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( evilston )	/* C67 (c) 1990 Spacy Industrial, Ltd */
	DRIVER( fhawk )		/* B70 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( fhawkj )	/* B70 (c) 1988 Taito Corporation (Japan) */
	DRIVER( plotting )	/* B96 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( plottinga )	/* B96 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( plottingu )	/* B96 (c) 1989 Taito Corporation Japan (US) */
	DRIVER( champwr )	/* C01 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( champwru )	/* C01 (c) 1989 Taito America Corporation (US) */
	DRIVER( champwrj )	/* C01 (c) 1989 Taito Corporation (Japan) */
	DRIVER( puzznic )	/* C20 (c) 1989 Taito Corporation (Japan) */
	DRIVER( puzznicj )	/* C20 (c) 1989 Taito Corporation (Japan) */
	DRIVER( horshoes )	/* C47 (c) 1990 Taito America Corporation (US) */
	DRIVER( palamed )	/* C63 (c) 1990 Taito Corporation (Japan) */
	DRIVER( palamedj )	/* C63 (c) 1990 Taito Corporation (Japan) */
	DRIVER( cachat )	/* ??? (c) 1993 Taito Corporation (Japan) */
	DRIVER( tubeit )	/* ??? no copyright message */
	DRIVER( cubybop )	/* ??? no copyright message */
	DRIVER( plgirls )	/* (c) 1992 Hot-B. */
	DRIVER( plgirls2 )	/* (c) 1993 Hot-B. */
	DRIVER( plgirls2j )	/* (c) 1993 Hot-B. */

	DRIVER( sokoban )
	DRIVER( speccies )
	DRIVER( sqij )

	/* Taito H-System games */
	DRIVER( syvalion )	/* B51 (c) 1988 Taito Corporation (Japan) */
	DRIVER( recordbr )	/* B56 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( dleague )	/* C02 (c) 1990 Taito Corporation (Japan) */
	DRIVER( dleaguej )	/* C02 (c) 1990 Taito Corporation (Japan) */

	/* Taito B-System games */
	DRIVER( masterw )	/* B72 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( masterwu )	/* B72 (c) 1989 America Corporation (US) */
	DRIVER( masterwj )	/* B72 (c) 1989 Taito Corporation (Japan) */
	DRIVER( yukiwo )	/* B72 (c) 1989 Taito Corporation Japan (World, prototype) */
	DRIVER( nastar )	/* B81 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( nastarw )	/* B81 (c) 1988 Taito America Corporation (US) */
	DRIVER( rastsag2 )	/* B81 (c) 1988 Taito Corporation (Japan) */
	DRIVER( rambo3 )	/* B93 (c) 1989 Taito Europe Corporation (Europe) */
	DRIVER( rambo3u )	/* B93 (c) 1989 Taito America Corporation (US) */
	DRIVER( rambo3p )	/* B93 (c) 1989 Taito Europe Corporation (Europe, Proto?) */
	DRIVER( crimec )	/* B99 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( crimecu )	/* B99 (c) 1989 Taito America Corporation (US) */
	DRIVER( crimecj )	/* B99 (c) 1989 Taito Corporation (Japan) */
	DRIVER( tetrist )	/* C12 (c) 1988 Sega Enterprises,Ltd. (Japan) */
	DRIVER( tetrista )	/* C35 (c) 1988 Sega Enterprises,Ltd. (Japan) */
	DRIVER( viofight )	/* C16 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( viofightu )	/* C16 (c) 1989 Taito America Corporation (US) */
	DRIVER( viofightj )	/* C16 (c) 1989 Taito Corporation (Japan) */
	DRIVER( ashura )	/* C43 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( ashuraj )	/* C43 (c) 1990 Taito Corporation (Japan) */
	DRIVER( ashurau )	/* C43 (c) 1990 Taito America Corporation (US) */
	DRIVER( hitice )	/* C59 (c) 1990 Williams (US) */
	DRIVER( hiticerb )	/* C59 (c) 1990 Williams (US, with riser board) */
	DRIVER( hiticej )	/* C59 (c) 1990 Taito Corporation (Japan) */
	DRIVER( sbm )		/* C69 (c) 1990 Taito Corporation (US) */
	DRIVER( sbmj )		/* C69 (c) 1990 Taito Corporation (Japan) */
	DRIVER( selfeena )	/* ??? (c) 1991 East Technology */
	DRIVER( silentd )	/* ??? (c) 1992 Taito Corporation Japan (World) */
	DRIVER( silentdj )	/* ??? (c) 1992 Taito Corporation (Japan) */
	DRIVER( silentdu )	/* ??? (c) 1992 Taito America Corporation (US) */
	DRIVER( ryujin )	/* ??? (c) 1993 Taito Corporation (Japan, ET910000B PCB) */
	DRIVER( ryujina )	/* ??? (c) 1993 Taito Corporation (Japan, ET910000A PCB) */
	DRIVER( qzshowby )	/* D72 (c) 1993 Taito Corporation (Japan) */
	DRIVER( pbobble )	/* ??? (c) 1994 Taito Corporation (Japan) */
	DRIVER( bublbust )	/* ??? (c) 1994 Taito America Corporation (USA) */
	DRIVER( spacedx )	/* D89 (c) 1994 Taito Corporation (US) */
	DRIVER( spacedxj )	/* D89 (c) 1994 Taito Corporation (Japan) */
	DRIVER( spacedxo )	/* D89 (c) 1994 Taito Corporation (Japan) */

	/* Taito Z-System games */
	DRIVER( contcirc )	/* B33 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( contcircu )	/* B33 (c) 1987 Taito America Corporation (US set 1) */
	DRIVER( contcircua )	/* B33 (c) 1987 Taito America Corporation (US set 2) */
	DRIVER( contcircj )	/* B33 (c) 1987 Taito Corporation (Japan) */
	DRIVER( chasehq )	/* B52 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( chasehqj )	/* B52 (c) 1988 Taito Corporation (Japan) */
	DRIVER( chasehqju )	/* B52 (c) 1988 Taito Corporation (Japan, upright?) */
	DRIVER( chasehqu )	/* B52 (c) 1988 Taito America Corporation (US) */
	DRIVER( enforce )	/* B58 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( enforcej )	/* B58 (c) 1988 Taito Corporation (Japan) */
	DRIVER( enforceja )	/* B58 (c) 1988 Taito Corporation (Japan, Analog Controls) */
	DRIVER( bshark )	/* C34 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( bsharku )	/* C34 (c) 1989 Taito America Corporation (US) */
	DRIVER( bsharkuo )	/* C34 (c) 1989 Taito America Corporation (US, older) */
	DRIVER( bsharkj )	/* C34 (c) 1989 Taito Corporation (Japan) */
	DRIVER( bsharkjjs )	/* C34 (c) 1989 Taito Corporation (Japan, Joystick) */
	DRIVER( sci )		/* C09 (c) 1989 Taito Corporation Japan (World set 1) */
	DRIVER( scia )		/* C09 (c) 1989 Taito Corporation Japan (World set 2) */
	DRIVER( scij )		/* C09 (c) 1989 Taito Corporation (Japan) */
	DRIVER( sciu )		/* C09 (c) 1989 Taito America Corporation (US) */
	DRIVER( scin )		/* C09 (c) 1991 hack (Negro Torino) */
	DRIVER( nightstr )	/* B91 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( nightstrj )	/* B91 (c) 1989 Taito Corporation (Japan) */
	DRIVER( nightstru )	/* B91 (c) 1989 Taito America Corporation (US) */
	DRIVER( aquajack )	/* B77 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( aquajacku )	/* B77 (c) 1990 Taito America Corporation (US) */
	DRIVER( aquajackj )	/* B77 (c) 1990 Taito Corporation (Japan) */
	DRIVER( spacegun )	/* C57 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( spacegunj )	/* C57 (c) 1990 Taito Corporation (Japan) */
	DRIVER( spacegunu )	/* C57 (c) 1990 Taito America Corporation (US) */
	DRIVER( dblaxle )	/* C78 (c) 1991 Taito America Corporation (US, Rev 1, set 1) */
	DRIVER( dblaxleua )	/* C78 (c) 1991 Taito America Corporation (US, Rev 1, set 2) */
	DRIVER( dblaxleu )	/* C78 (c) 1991 Taito America Corporation (US) */
	DRIVER( dblaxleul )	/* C78 (c) 1991 Taito America Corporation (US, Rev 1, Linkable) */
	DRIVER( pwheelsj )	/* C78 (c) 1991 Taito Corporation (Japan, Rev 2, Linkable) */
	DRIVER( racingb )	/* C84 (c) 1991 Taito Corporation Japan (World) */
	DRIVER( racingbj )	/* C84 (c) 1991 Taito Corporation (Japan) */

	/* Taito Air System games */
	DRIVER( topland )	/* B62 (c) 1988 Taito Coporation Japan (World) */
	DRIVER( ainferno )	/* C45 (c) 1990 Taito America Corporation (US) */
	DRIVER( ainfernou )	/* C45 (c) 1990 Taito America Corporation (US) */

	/* Taito Midnight Landing games */
	DRIVER( mlanding )	/* B09 (c) 1987 Taito America Corporation (Germany) */
	DRIVER( mlandingj )	/* B09 (c) 1987 Taito Corporation (Japan, rev 3) */

	/* enhanced Z-System hardware games */
	DRIVER( gunbustr )	/* D27 (c) 1992 Taito Corporation (Japan) */
	DRIVER( gunbustrj )	/* D27 (c) 1992 Taito Corporation (Japan) */
	DRIVER( superchs )	/* D46 (c) 1992 Taito America Corporation (US) */
	DRIVER( superchsu )	/* D46 (c) 1992 Taito America Corporation (US) */
	DRIVER( groundfx )	/* D51 (c) 1992 Taito Coporation */
	DRIVER( undrfire )	/* D67 (c) 1993 Taito Coporation Japan (World) */
	DRIVER( undrfireu )	/* D67 (c) 1993  Taito America Corporation (US) */
	DRIVER( undrfirej )	/* D67 (c) 1993 Taito Coporation (Japan) */
	DRIVER( cbombers )	/* D?? (c) 1994 Taito Coporation Japan (World) */
	DRIVER( galastrm )	/* C99 (c) 1992 Taito Corporation (Japan) */

	/* Taito F2 games */
	DRIVER( finalb )	/* B82 (c) 1988 Taito Corporation Japan (World) */
	DRIVER( finalbj )	/* B82 (c) 1988 Taito Corporation (Japan) */
	DRIVER( finalbu )	/* B82 (c) 1988 Taito America Corporation (US) */
	DRIVER( dondokod )	/* B95 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( dondokodu )	/* B95 (c) 1989 Taito America Corporation (US) */
	DRIVER( dondokodj )	/* B95 (c) 1989 Taito Corporation (Japan) */
	DRIVER( megablst )	/* C11 (c) 1989 Taito Corporation Japan (World) */
	DRIVER( megablstj )	/* C11 (c) 1989 Taito Corporation (Japan) */
	DRIVER( thundfox )	/* C28 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( thundfoxu )	/* C28 (c) 1990 Taito America Corporation (US) */
	DRIVER( thundfoxj )	/* C28 (c) 1990 Taito Corporation (Japan) */
	DRIVER( cameltry )	/* C38 (c) 1989 Taito America Corporation (US) */
	DRIVER( cameltryu )	/* C38 (c) 1989 Taito America Corporation (US) */
	DRIVER( cameltryau )	/* C38 (c) 1989 Taito America Corporation (US) */
	DRIVER( cameltryj )	/* C38 (c) 1989 Taito Corporation (Japan) */
	DRIVER( qtorimon )	/* C41 (c) 1990 Taito Corporation (Japan) */
	DRIVER( liquidk )	/* C49 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( liquidku )	/* C49 (c) 1990 Taito America Corporation (US) */
	DRIVER( mizubaku )	/* C49 (c) 1990 Taito Corporation (Japan) */
	DRIVER( quizhq )	/* C53 (c) 1990 Taito Corporation (Japan) */
	DRIVER( ssi )		/* C64 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( majest12j )	/* C64 (c) 1990 Taito Corporation (Japan) */
	DRIVER( gunfront )	/* C71 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( gunfrontj )	/* C71 (c) 1990 Taito Corporation (Japan) */
	DRIVER( growl )		/* C74 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( growla )	/* C74 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( growlu )	/* C74 (c) 1990 Taito America Corporation (US) */
	DRIVER( runark )	/* C74 (c) 1990 Taito Corporation (Japan) */
	DRIVER( mjnquest )	/* C77 (c) 1990 Taito Corporation (Japan) */
	DRIVER( mjnquestb )	/* C77 (c) 1990 Taito Corporation (Japan) */
	DRIVER( footchmp )	/* C80 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( htheroj )	/* C80 (c) 1990 Taito Corporation (Japan) */
	DRIVER( euroch92 )	/*     (c) 1992 Taito Corporation Japan (World) */
	DRIVER( koshien )	/* C81 (c) 1990 Taito Corporation (Japan) */
	DRIVER( yuyugogo )	/* C83 (c) 1990 Taito Corporation (Japan) */
	DRIVER( ninjak )	/* C85 (c) 1990 Taito Corporation Japan (World) */
	DRIVER( ninjakj )	/* C85 (c) 1990 Taito Corporation (Japan) */
	DRIVER( ninjaku )	/* C85 (c) 1990 Taito Corporation (Japan) */
	DRIVER( solfigtr )	/* C91 (c) 1991 Taito Corporation Japan (World) */
	DRIVER( qzquest )	/* C92 (c) 1991 Taito Corporation (Japan) */
	DRIVER( pulirula )	/* C98 (c) 1991 Taito Corporation Japan (World) */
	DRIVER( pulirulaj )	/* C98 (c) 1991 Taito Corporation (Japan) */
	DRIVER( metalb )	/* D16? (c) 1991 Taito Corporation Japan (World) */
	DRIVER( metalbj )	/* D12 (c) 1991 Taito Corporation (Japan) */
	DRIVER( qzchikyu )	/* D19 (c) 1991 Taito Corporation (Japan) */
	DRIVER( yesnoj )	/* D20 (c) 1992 Taito Corporation (Japan) */
	DRIVER( deadconx )	/* D28 (c) 1992 Taito Corporation Japan (World) */
	DRIVER( deadconxj )	/* D28 (c) 1992 Taito Corporation (Japan) */
	DRIVER( dinorex )	/* D39 (c) 1992 Taito Corporation Japan (World) */
	DRIVER( dinorexj )	/* D39 (c) 1992 Taito Corporation (Japan) */
	DRIVER( dinorexu )	/* D39 (c) 1992 Taito America Corporation (US) */
	DRIVER( qjinsei )	/* D48 (c) 1992 Taito Corporation (Japan) */
	DRIVER( qcrayon )	/* D55 (c) 1993 Taito Corporation (Japan) */
	DRIVER( qcrayon2 )	/* D63 (c) 1993 Taito Corporation (Japan) */
	DRIVER( driftout )	/* (c) 1991 Visco */
	DRIVER( driftoutj )	/* (c) 1991 Visco */
	DRIVER( driveout )	/* bootleg */

	/* Taito F3 games */
	DRIVER( ringrage )	/* D21 (c) 1992 Taito Corporation Japan (World) */
	DRIVER( ringragej )	/* D21 (c) 1992 Taito Corporation (Japan) */
	DRIVER( ringrageu )	/* D21 (c) 1992 Taito America Corporation (US) */
	DRIVER( arabianm )	/* D29 (c) 1992 Taito Corporation Japan (World) */
	DRIVER( arabianmj )	/* D29 (c) 1992 Taito Corporation (Japan) */
	DRIVER( arabianmu )	/* D29 (c) 1992 Taito America Corporation (US) */
	DRIVER( ridingf )	/* D34 (c) 1992 Taito Corporation Japan (World) */
	DRIVER( ridingfj )	/* D34 (c) 1992 Taito Corporation (Japan) */
	DRIVER( ridingfu )	/* D34 (c) 1992 Taito America Corporation (US) */
	DRIVER( gseeker )	/* D40 (c) 1992 Taito Corporation Japan (World) */
	DRIVER( gseekerj )	/* D40 (c) 1992 Taito Corporation (Japan) */
	DRIVER( gseekeru )	/* D40 (c) 1992 Taito America Corporation (US) */
	DRIVER( commandw )	/* prototype */
	DRIVER( cupfinal )	/* D49 (c) 1993 Taito Corporation Japan (World) */
	DRIVER( hthero93 )	/* D49 (c) 1993 Taito Corporation (Japan) */
	DRIVER( hthero93u )	/* D49 (c) 1993 Taito America Corporation (US) */
	DRIVER( trstar )	/* D53 (c) 1993 Taito Corporation Japan (World) */
	DRIVER( trstarj )	/* D53 (c) 1993 Taito Corporation (Japan) */
	DRIVER( trstaro )	/* D53 (c) 1993 Taito Corporation (World) */
	DRIVER( trstaroj )	/* D53 (c) 1993 Taito Corporation (Japan) */
	DRIVER( prmtmfgt )	/* D53 (c) 1993 Taito Corporation (US) */
	DRIVER( prmtmfgto )	/* D53 (c) 1993 Taito Corporation (US) */
	DRIVER( gunlock )	/* D66 (c) 1993 Taito Corporation Japan (World) */
	DRIVER( rayforcej )	/* D66 (c) 1993 Taito Corporation (Japan) */
	DRIVER( rayforce )	/* D66 (c) 1993 Taito America Corporation (US) */
	DRIVER( scfinals )	/* D68 (c) 1993 Taito Corporation Japan (World, v2.2O, single PCB) */
	DRIVER( scfinalso )	/* D68 (c) 1993 Taito Corporation Japan (World, v2.1O, single PCB) */
	DRIVER( scfinalsoc )	/* D68 (c) 1993 Taito Corporation Japan (World, v2.1O, F3 cartridge) */
	DRIVER( lightbr )	/* D69 (c) 1993 Taito Corporation Japan (World) */
	DRIVER( lightbrj )	/* D69 (c) 1993 Taito Corporation (Japan) */
	DRIVER( dungeonm )	/* D69 (c) 1993 Taito Corporation Japan (World) */
	DRIVER( dungeonmu )	/* D69 (c) 1993 Taito America Corporation (US) */
	DRIVER( intcup94 )	/* D78 (c) 1994 Taito */
	DRIVER( hthero94 )	/* D78 (c) 1994 Taito */
	DRIVER( kaiserkn )	/* D84 (c) 1994 Taito Corporation Japan (World) */
	DRIVER( kaiserknj )	/* D84 (c) 1994 Taito Corporation (Japan) */
	DRIVER( gblchmp )	/* D84 (c) 1994 Taito America Corporation (US) */
	DRIVER( dankuga )	/* D84? (c) 1994 Taito Corporation (Japan) */
	DRIVER( dariusg )	/* D87 (c) 1994 Taito Corporation Japan (World) */
	DRIVER( dariusgj )	/* D87 (c) 1994 Taito Corporation (Japan) */
	DRIVER( dariusgu )	/* D87 (c) 1994 Taito America Corporation (US) */
	DRIVER( dariusgx )	/* D87 (c) 1994 Taito Corporation */
	DRIVER( bublbob2 )	/* D90 (c) 1994 Taito Corporation Japan (World, v2.6O) */
	DRIVER( bublbob2o )	/* D90 (c) 1994 Taito Corporation Japan (World, v2.5O) */
	DRIVER( bublbob2p )	/* D90 (c) 1993 Taito Corporation Japan (Prototype) */
	DRIVER( bubsymphe )	/* D90 (c) 1994 Taito Corporation Japan (Europe) */
	DRIVER( bubsymphu )	/* D90 (c) 1994 Taito America Corporation (US) */
	DRIVER( bubsymphj )	/* D90 (c) 1994 Taito Corporation (Japan) */
	DRIVER( spcinvdj )	/* D93 (c) 1994 Taito Corporation (Japan) */
	DRIVER( pwrgoal )	/* D94 (c) 1995 Taito Corporation Japan (World) */
	DRIVER( hthero95 )	/* D94 (c) 1995 Taito Corporation (Japan) */
	DRIVER( hthero95u )	/* D94 (c) 1995 Taito America Corporation (US) */
	DRIVER( hthero95a )	/* D94 (c) 1995 Taito Corporation Japan (Asia) */
	DRIVER( qtheater )	/* D95 (c) 1994 Taito Corporation (Japan) */
	DRIVER( elvactr )	/* E02 (c) 1994 Taito Corporation Japan (World) */
	DRIVER( elvactrj )	/* E02 (c) 1994 Taito Corporation (Japan) */
	DRIVER( elvact2u )	/* E02 (c) 1994 Taito America Corporation (US) */
	DRIVER( recalh )	/* prototype */
	DRIVER( spcinv95 )	/* E06 (c) 1995 Taito Corporation Japan (World) */
	DRIVER( spcinv95u )	/* E06 (c) 1995 Taito America Corporation (US) */
	DRIVER( akkanvdr )	/* E06 (c) 1995 Taito Corporation (Japan) */
	DRIVER( twinqix )	/* ??? (c) 1995 Taito America Corporation (US) */
	DRIVER( quizhuhu )	/* E08 (c) 1995 Taito Corporation (Japan) */
	DRIVER( pbobble2 )	/* E10 (c) 1995 Taito Corporation Japan (World, v2.3O) */
	DRIVER( pbobble2o )	/* E10 (c) 1995 Taito Corporation Japan (World, v2.2O) */
	DRIVER( pbobble2j )	/* E10 (c) 1995 Taito Corporation (Japan) */
	DRIVER( pbobble2u )	/* E10 (c) 1995 Taito America Corporation (US) */
	DRIVER( pbobble2x )	/* E10 (c) 1995 Taito Corporation (Japan) */
	DRIVER( gekiridn )	/* E11 (c) 1995 Taito Corporation (World) */
	DRIVER( gekiridnj )	/* E11 (c) 1995 Taito Corporation (Japan) */
	DRIVER( tcobra2 )	/* E15 (c) 1995 Taito Corporation (Japan) */
	DRIVER( tcobra2u )	/* E15 (c) 1995 Taito Corporation (Japan) */
	DRIVER( ktiger2 )	/* E15 (c) 1995 Taito Corporation (Japan) */
	DRIVER( bubblem )	/* E21 (c) 1995 Taito Corporation Japan (World) */
	DRIVER( bubblemu )	/* E21 (c) 1996 Taito America Corporation (US) */
	DRIVER( bubblemj )	/* E21 (c) 1995 Taito Corporation (Japan) */
	DRIVER( cleopatr )	/* E28 (c) 1996 Taito Corporation (Japan) */
	DRIVER( cleopatro )	/* E28 (c) 1996 Taito Corporation (bootleg) */
	DRIVER( pbobble3 )	/* E29 (c) 1996 Taito Corporation (World) */
	DRIVER( pbobble3u )	/* E29 (c) 1996 Taito Corporation (US) */
	DRIVER( pbobble3j )	/* E29 (c) 1996 Taito Corporation (Japan) */
	DRIVER( arkretrn )	/* E36 (c) 1997 Taito Corporation (World) */
	DRIVER( arkretrnu )	/* E36 (c) 1997 Taito Corporation (US) */
	DRIVER( arkretrnj )	/* E36 (c) 1997 Taito Corporation (Japan) */
	DRIVER( kirameki )	/* E44 (c) 1997 Taito Corporation (Japan) */
	DRIVER( puchicar )	/* E46 (c) 1997 Taito Corporation (World) */
	DRIVER( puchicaru )	/* E46 (c) 1997 Taito America Corporation (US) */
	DRIVER( puchicarj )	/* E46 (c) 1997 Taito Corporation (Japan) */
	DRIVER( pbobble4 )	/* E49 (c) 1997 Taito Corporation (World) */
	DRIVER( pbobble4j )	/* E49 (c) 1997 Taito Corporation (Japan) */
	DRIVER( pbobble4u )	/* E49 (c) 1997 Taito Corporation (US) */
	DRIVER( popnpop )	/* E51 (c) 1997 Taito Corporation (World) */
	DRIVER( popnpopj )	/* E51 (c) 1997 Taito Corporation (Japan) */
	DRIVER( popnpopu )	/* E51 (c) 1997 Taito Corporation (US) */
	DRIVER( landmakr )	/* E61 (c) 1998 Taito Corporation (World) */
	DRIVER( landmakrj )	/* E61 (c) 1998 Taito Corporation (Japan) */
	DRIVER( landmakrp )	/* E61 (c) 1998 Taito Corporation (World, prototype) */

	/* Taito JC System */
	DRIVER( dangcurv )	/* E09 (c) 1995 Taito Corporation (Ver 2.9 O) */
	DRIVER( dangcurvj )	/* E09 (c) 1995 Taito Corporation (Ver 2.2 J) */
	DRIVER( landgear )	/* E17 (c) 1995 Taito Corporation (Ver 4.2 O) */
	DRIVER( landgearj )	/* E17 (c) 1995 Taito Corporation (Ver 4.2 J) */
	DRIVER( landgeara )	/* E17 (c) 1995 Taito Corporation (Ver 3.1 O) */
	DRIVER( landgearja )	/* E17 (c) 1995 Taito Corporation (Ver 3.0 J) */
	DRIVER( sidebs )	/* E23 (c) 1996 Taito Corporation (Ver 3.0 OK) */
	DRIVER( sidebsj )	/* E23 (c) 1996 Taito Corporation (Ver 2.7 J) */
	DRIVER( sidebsja )	/* E23 (c) 1996 Taito Corporation (Ver 2.6 J) */
	DRIVER( sidebsjb )	/* E23 (c) 1996 Taito Corporation (Ver 2.5 J) */
	DRIVER( dendego )	/* E35 (c) 1996 Taito Corporation (Ver 2.3 J) */
	DRIVER( dendegoa )	/* E35 (c) 1996 Taito Corporation (Ver 2.2 J) */
	DRIVER( dendegox )	/* E35 (c) 1996 Taito Corporation (EX Ver 2.4 J) */
	DRIVER( sidebs2 )	/* E38 (c) 1997 Taito Corporation (Ver 2.6 OK) */
	DRIVER( sidebs2u )	/* E38 (c) 1997 Taito America Corporation (Ver 2.6 A) */
	DRIVER( sidebs2j )	/* E38 (c) 1997 Taito Corporation (Evoluzione RR Ver 3.1 J) */
	DRIVER( sidebs2ja )	/* E38 (c) 1997 Taito Corporation (Evoluzione Ver 2.4 J) */
	DRIVER( dendego2 )	/* E52 (c) 1998 Taito Corporation (Ver 2.5 J) */
	DRIVER( dendego23k )	/* E52 (c) 1998 Taito Corporation (3000-bandai Ver 2.20 J) */

	/* Taito "Wolf" System */
	DRIVER( pf2012 )	/* E59 (c) 1998 Taito (Ver 2.04J) */

	/* Toaplan games */
	DRIVER( perfrman )	/* (c) 1985 Data East Corporation (Japan) */
	DRIVER( perfrmanu )	/* (c) 1985 Data East USA (US) */
	DRIVER( tigerh )	/* A47 (c) 1985 Taito America  Corporation   GX-551 [not a Konami board!] */
	DRIVER( tigerhb1 )	/* A47 (c) 1985 Taito Corporation   GX-551 [not a Konami board!] */
	DRIVER( tigerhj )	/* A47 (c) 1985 Taito Corporation   GX-551 [not a Konami board!] */
	DRIVER( tigerhb3 )	/* bootleg but (c) 1985 Taito Corporation */
	DRIVER( tigerhb2 )	/* bootleg but (c) 1985 Taito Corporation */
	DRIVER( slapfigh )	/* TP-??? */
	DRIVER( slapfigha )	/* TP-??? */
	DRIVER( slapfighb1 )	/* bootleg but (c) 1986 Taito Corporation */
	DRIVER( slapfighb2 )	/* bootleg but (c) 1986 Taito Corporation */
	DRIVER( slapfighb3 )	/* bootleg */
	DRIVER( alcon )		/* TP-??? */
	DRIVER( grdian )	/* A68 (c) 1986 Taito Corporation */
	DRIVER( getstarj )	/* A68 (c) 1986 Taito Corporation */
	DRIVER( getstarb2 )	/* GX-006 bootleg but (c) 1986 Taito Corporation */
	DRIVER( getstarb1 )	/* GX-006 bootleg but (c) 1986 Taito Corporation */
	DRIVER( mjsister )	/* (c) 1986 Toaplan */

	DRIVER( fshark )	/* TP-007 (c) 1987 Taito Corporation (World) */
	DRIVER( skyshark )	/* TP-007 (c) 1987 Taito America Corporation + Romstar license (US) */
	DRIVER( skysharka )	/* TP-007 (c) 1987 Taito America Corporation + Romstar license (US) */
	DRIVER( hishouza )	/* TP-007 (c) 1987 Taito Corporation (Japan) */
	DRIVER( fsharkb )	/* bootleg */
	DRIVER( hishouzab )	/* bootleg */
	DRIVER( fsharkbt )	/* bootleg */
	DRIVER( fnshark )	/* bootleg */
	DRIVER( skysharkb )	/* bootleg */
	DRIVER( wardner )	/* TP-009 (c) 1987 Taito Corporation Japan (World) */
	DRIVER( wardnerb )	/* bootleg */
	DRIVER( pyros )		/* TP-009 (c) 1987 Taito America Corporation (US) */
	DRIVER( wardnerj )	/* TP-009 (c) 1987 Taito Corporation (Japan) */
	DRIVER( twincobr )	/* TP-011 (c) 1987 Taito Corporation (World) */
	DRIVER( twincobru )	/* TP-011 (c) 1987 Taito America Corporation + Romstar license (US) */
	DRIVER( ktiger )	/* TP-011 (c) 1989 Taito Corporation (Japan) */
	DRIVER( ktigera )	/* TP-011 (c) 1987 Taito Corporation (Japan) */
	DRIVER( gulfwar2 )	/* (c) 1991 Comad */
	DRIVER( gulfwar2a )	/* (c) 1991 Comad */

	DRIVER( rallybik )	/* TP-012 (c) 1988 Taito */
	DRIVER( truxton )	/* TP-013B (c) 1988 Taito */
	DRIVER( hellfire )	/* TP-??? (c) 1989 Toaplan + Taito license */
	DRIVER( hellfire1 )	/* TP-??? (c) 1989 Toaplan + Taito license */
	DRIVER( hellfire1a )	/* TP-??? (c) 1989 Toaplan + Taito license */

	/* AdvanceMAME new games from ThunderMAME32Plus-v0.106X/ThunderMAME32Plus-2015-09-02-src.7z */
	DRIVER( hellfire2a )	/* TP-??? (c) 1989 Toaplan + Taito license */

	DRIVER( zerowing )	/* TP-015 (c) 1989 Toaplan */
	DRIVER( zerowing1 )	/* TP-015 (c) 1989 Toaplan */

	/* AdvanceMAME new games from ThunderMAME32Plus-v0.106X/ThunderMAME32Plus-2015-09-02-src.7z */
	DRIVER( zerowingw )	/* TP-015 (c) 1989 Toaplan */

	DRIVER( demonwld )	/* TP-016 (c) 1990 Toaplan (+ Taito license when set to Japan) */
	DRIVER( demonwld1 )	/* TP-016 (c) 1989 Toaplan */
	DRIVER( demonwld2 )	/* TP-016 (c) 1989 Toaplan + Taito license */
	DRIVER( demonwld3 )	/* TP-016 (c) 1989 Toaplan */

	/* AdvanceMAME new games from ThunderMAME32Plus-v0.106X/ThunderMAME32Plus-2015-09-02-src.7z */
	DRIVER( demonwld4 )	/* TP-016 (c) 1989 Toaplan */
	DRIVER( demonwld5 )	/* TP-016 (c) 1989 Toaplan + APM Electronics license */

	DRIVER( fireshrk )	/* TP-017 (c) 1990 Toaplan */
	DRIVER( samesame )	/* TP-017 (c) 1989 Toaplan */
	DRIVER( samesame2 )	/* TP-017 (c) 1989 Toaplan */
	DRIVER( outzone )	/* TP-018 (c) 1990 Toaplan */
	DRIVER( outzoneh )	/* TP-018 (c) 1990 Toaplan */
	DRIVER( outzonea )	/* TP-018 (c) 1990 Toaplan */
	DRIVER( outzonec )	/* TP-018 (c) 1990 Toaplan */

	/* AdvanceMAME new games from ThunderMAME32Plus-v0.106X/ThunderMAME32Plus-2015-09-02-src.7z */
	DRIVER( outzoneb )	/* TP-018 (c) 1990 Toaplan */
	DRIVER( outzonecv )	/* TP-015 (c) 1990 Toaplan */

	DRIVER( vimana )	/* TP-019 (c) 1991 Toaplan (+ Tecmo license when set to Japan) */
	DRIVER( vimanaj )	/* TP-019 (c) 1991 Toaplan (+ Tecmo license when set to Japan)  */
	DRIVER( vimanan )	/* TP-019 (c) 1991 Toaplan (+ Nova Apparate GMBH & Co license) */
	DRIVER( snowbros )	/* MIN16-02 (c) 1990 Toaplan + Romstar license */
	DRIVER( snowbrosa )	/* MIN16-02 (c) 1990 Toaplan + Romstar license */
	DRIVER( snowbrosb )	/* MIN16-02 (c) 1990 Toaplan + Romstar license */
	DRIVER( snowbrosc )	/* MIN16-02 (c) 1990 Toaplan + Romstar license */
	DRIVER( snowbrosj )	/* MIN16-02 (c) 1990 Toaplan */
	DRIVER( wintbob )	/* bootleg */
	DRIVER( honeydol )	/* (c) 1995 Barko Corp */
		/* SemiCom games on snowbros like hardware */
	DRIVER( hyperpac )	/* (c) 1995 SemiCom */
	DRIVER( hyperpacb )	/* bootleg */
	DRIVER( twinkle )	/* (c) 1997 SemiCom */
	DRIVER( toppyrap )	/* (c) 1996 SemiCom */
	DRIVER( cookbib2 )	/* (c) 1996 SemiCom */
	DRIVER( cookbib3 )	/* (c) 1997 SemiCom */
    DRIVER( pzlbreak )	/* (c) 1997 SemiCom */
	DRIVER( 3in1semi )	/* (c) 1998 SemiCom */
	DRIVER( moremore )	/* (c) 1999 SemiCom + Exit */
	DRIVER( moremorp )	/* (c) 1999 SemiCom + Exit */
	DRIVER( 4in1boot )	/* (c) 2002 but bootleg of 1999 release? */
	DRIVER( snowbro3 )	/* (c) 2002 but hack / bootleg of snowbros? */
	DRIVER( finalttr )	/* (c) 1993 Jeil Computer System */
    DRIVER( toto )      /* (c) 1996 Softclub */

	/* More Toaplan Games */
	DRIVER( tekipaki )	/* TP-020 (c) 1991 Toaplan */
	DRIVER( ghox )		/* TP-021 (c) 1991 Toaplan */
	DRIVER( dogyuun )	/* TP-022 (c) 1992 Toaplan */
	DRIVER( dogyuunto )	/* TP-022 (c) 1992 Toaplan */
	DRIVER( kbash )		/* TP-023 (c) 1993 Toaplan */
	DRIVER( kbash2 )	/* bootleg */
	DRIVER( truxton2 )	/* TP-024 (c) 1992 Toaplan */
	DRIVER( pipibibs )	/* TP-025 */
	DRIVER( whoopee )	/* TP-025 */
	DRIVER( pipibibsbl )	/* (c) 1991 Ryouta Kikaku (bootleg?) */
	DRIVER( fixeight )	/* TP-026 (c) 1992 + Taito license */
	DRIVER( fixeightbl )	/* bootleg */
	DRIVER( vfive )		/* TP-027 (c) 1993 Toaplan (Japan) */
	DRIVER( grindstm )	/* TP-027 (c) 1993 Toaplan + Unite Trading license (Korea) */
	DRIVER( grindstma )	/* TP-027 (c) 1993 Toaplan + Unite Trading license (Korea) */
	DRIVER( batsugun )	/* TP-030 (c) 1993 Toaplan */
	DRIVER( batsuguna )	/* TP-030 (c) 1993 Toaplan */
	DRIVER( batsugunsp )	/* TP-??? (c) 1993 Toaplan */
	DRIVER( snowbro2 )	/* TP-??? (c) 1994 Hanafram */
		/* see http://www.vsa-ag.ch/r8zing/ for a list of Raizing/8ing games */
	DRIVER( sstriker )	/* (c) 1993 Raizing */
	DRIVER( sstrikerk )	/* (c) 1993 Raizing */
	DRIVER( mahoudai )	/* (c) 1993 Raizing + Able license */
	DRIVER( shippumd )	/* (c) 1994 Raizing/8ing */
	DRIVER( kingdmgp )	/* (c) 1994 Raizing/8ing (hack?) */

	/* AdvanceMAME new games from ThunderMAME32Plus-v0.106X/ThunderMAME32Plus-2015-09-02-src.7z */
	DRIVER( bgaregga )	/* (c) 1996 Raizing/8ing */
	DRIVER( bgareggahk )	/* (c) 1996 Raizing/8ing */
	DRIVER( bgaregganv )	/* (c) 1996 Raizing/8ing */
	DRIVER( bgareggat2 )	/* (c) 1996 Raizing/8ing */
	DRIVER( bgareggacn )	/* (c) 1996 Raizing/8ing */
	DRIVER( bgareggatw )	/* (c) 1996 Raizing/8ing */
	DRIVER( bgaregga01 )
	DRIVER( kgpe )
	DRIVER( batrider )  /* (c) 1998 Raizing/8ing */
	DRIVER( batrideru )   /* (c) 1998 Raizing/8ing */
	DRIVER( batriderc )   /* (c) 1998 Raizing/8ing */
	DRIVER( batriderj )   /* (c) 1998 Raizing/8ing */
	DRIVER( batriderk )   /* (c) 1998 Raizing/8ing */
	DRIVER( batriderja )  /* (c) 1998 Raizing/8ing */
	DRIVER( batridert )  /* (c) 1998 Raizing/8ing */
	DRIVER( bbakraid )  /* (c) 1999 8ing */
	DRIVER( bbakraidj )  /* (c) 1999 8ing */
	DRIVER( bbakraidja )   /* (c) 1999 8ing */

/*
 * Toa Plan's board list
 * (translated from http://www.aianet.ne.jp/~eisetu/rom/rom_toha.html)
 *
 * Title              ROMno.   Remark(1)   Remark(2)
 * Tiger Heli           A47      GX-551
 * Hishouzame           B02      TP-007
 * Kyukyoku Tiger       B30      TP-011
 * Dash Yarou           B45      TP-012
 * Tatsujin             B65      TP-013B   M6100649A
 * Zero Wing            O15      TP-015
 * Horror Story         O16      TP-016
 * Same!Same!Same!      O17      TP-017
 * Out Zone                      TP-018
 * Vimana                        TP-019
 * Teki Paki            O20      TP-020
 * Ghox               TP-21      TP-021
 * Dogyuun                       TP-022
 * Tatsujin Oh                   TP-024    *1
 * Fixeight                      TP-026
 * V-V                           TP-027
 *
 * *1 There is a doubt this game uses TP-024 board and TP-025 romsets.
 *
 *    86 Mahjong Sisters                                 Kit 2P 8W+2B     HC    Mahjong TP-
 *    88 Dash                                            Kit 2P 8W+2B                   TP-
 *    89 Fire Shark                                      Kit 2P 8W+2B     VC    Shooter TP-017
 *    89 Twin Hawk                                       Kit 2P 8W+2B     VC    Shooter TP-
 *    91 Whoopie                                         Kit 2P 8W+2B     HC    Action
 *    92 Teki Paki                                       Kit 2P                         TP-020
 *    92 Ghox                                            Kit 2P Paddle+1B VC    Action  TP-021
 * 10/92 Dogyuun                                         Kit 2P 8W+2B     VC    Shooter TP-022
 * 92/93 Knuckle Bash                 Atari Games        Kit 2P 8W+2B     HC    Action  TP-023
 * 10/92 Tatsujin II/Truxton II       Taito              Kit 2P 8W+2B     VC    Shooter TP-024
 * 10/92 Truxton II/Tatsujin II       Taito              Kit 2P 8W+2B     VC    Shooter TP-024
 *       Pipi & Bipi                                                                    TP-025
 *    92 Fix Eight                                       Kit 2P 8W+2B     VC    Action  TP-026
 * 12/92 V  -  V (5)/Grind Stormer                       Kit 2P 8W+2B     VC    Shooter TP-027
 *  1/93 Grind Stormer/V - V (Five)                      Kit 2P 8W+2B     VC    Shooter TP-027
 *  2/94 Batsugun                                        Kit 2P 8W+2B     VC            TP-
 *  4/94 Snow Bros. 2                                    Kit 2P 8W+2B     HC    Action  TP-
 */

	/* Cave games */
	/* Cave was formed in 1994 from the ruins of Toaplan, like Raizing was. */
	DRIVER( pwrinst2 )	/* (c) 1994 Atlus */
	DRIVER( pwrinst2a )	/* (c) 1994 Atlus */
	DRIVER( pwrinst2j )	/* (c) 1994 Atlus */
	DRIVER( plegends )	/* (c) 1994 Atlus */
	DRIVER( plegendsj )	/* (c) 1994 Atlus */
	DRIVER( mazinger )	/* (c) 1994 Banpresto (country is in EEPROM) */
	DRIVER( donpachi )	/* (c) 1995 Atlus/Cave */
	DRIVER( donpachij )	/* (c) 1995 Atlus/Cave */
	DRIVER( donpachikr )	/* (c) 1995 Atlus/Cave */
	DRIVER( metmqstr )	/* (c) 1995 Banpresto / Pandorabox */
	DRIVER( nmaster )	/* (c) 1995 Banpresto / Pandorabox */
	DRIVER( sailormn )	/* (c) 1995 Banpresto (country is in EEPROM) */
	DRIVER( sailormnne )	/* (c) 1995 Banpresto (country is in EEPROM) */
	DRIVER( agallet )	/* (c) 1996 Banpresto / Gazelle (country is in EEPROM) */
	DRIVER( hotdogst )	/* (c) 1996 Marble */
	DRIVER( ddonpach )	/* (c) 1997 Atlus/Cave */
	DRIVER( ddonpachj )	/* (c) 1997 Atlus/Cave */
	DRIVER( ddonpachjh )
	DRIVER( dfeveron )	/* (c) 1998 Cave + Nihon System license */
	DRIVER( feversos )	/* (c) 1998 Cave + Nihon System license */
	DRIVER( esprade )	/* (c) 1998 Atlus/Cave */
	DRIVER( espradej )	/* (c) 1998 Atlus/Cave (Japan) */
	DRIVER( espradejo )	/* (c) 1998 Atlus/Cave (Japan) */
	DRIVER( uopoko )	/* (c) 1998 Cave + Jaleco license */
	DRIVER( uopokoj )	/* (c) 1998 Cave + Jaleco license */
	DRIVER( guwange )	/* (c) 1999 Atlus/Cave */
	DRIVER( guwanges )	/* (c) 2000 Atlus/Cave */
	DRIVER( gaia )		/* (c) 1999 Noise Factory */
	DRIVER( ppsatan )
	DRIVER( crusherm )
	DRIVER( theroes )
	DRIVER( korokoro )	/* (c) 1999 Takumi */

	/* Kyugo games */
	/* Kyugo only made four games: Repulse, Flash Gal, SRD Mission and Air Wolf. */
	/* Gyrodine was made by Crux. Crux was antecedent of Toa Plan, and spin-off from Orca. */
	DRIVER( gyrodine )	/* (c) 1984 Crux */
	DRIVER( gyrodinet )	/* (c) 1984 Crux (Taito Corporation license) */
	DRIVER( sonofphx )	/* bootleg (Associated Overseas MFR, Inc.) */
	DRIVER( repulse )	/* (c) 1985 Sega */
	DRIVER( 99lstwar )	/* (c) 1985 Crux / Proma */
	DRIVER( 99lstwara )	/* (c) 1985 Crux / Proma */
	DRIVER( 99lstwark )	/* (c) 1985 Crux / Kyugo */
	DRIVER( flashgal )	/* (c) 1985 Kyugo / Sega */
	DRIVER( flashgala )	/* (c) 1985 Kyugo / Sega */
	DRIVER( srdmissn )	/* (c) 1986 Kyugo / Taito Corporation */
	DRIVER( fx )		/* bootleg */
	DRIVER( legend )	/* no copyright notice [1986 Sega/Coreland?] */
	DRIVER( airwolf )	/* (c) 1987 Kyugo */
	DRIVER( skywolf )	/* bootleg */
	DRIVER( skywolf2 )	/* bootleg */

	/* Williams games */
	DRIVER( defender )	/* (c) 1980 */
	DRIVER( defenderg )	/* (c) 1980 */
	DRIVER( defenderb )	/* (c) 1980 */
	DRIVER( defndjeu )	/* bootleg */
	DRIVER( tornado1 )	/* bootleg */
	DRIVER( tornado2 )	/* bootleg */
	DRIVER( zero )		/* bootleg */
	DRIVER( defcmnd )	/* bootleg */
	DRIVER( defence )	/* bootleg */
	DRIVER( startrkd )	/* bootleg */
	DRIVER( mayday )
	DRIVER( maydaya )
	DRIVER( maydayb )
	DRIVER( colony7 )	/* (c) 1981 Taito */
	DRIVER( colony7a )	/* (c) 1981 Taito */
	DRIVER( jin )		/* Falcon bootleg/hack */
	DRIVER( stargate )	/* (c) 1981 */
	DRIVER( conquest )
	DRIVER( robotron )	/* (c) 1982 */
	DRIVER( robotronyo )	/* (c) 1982 */
	DRIVER( joust )		/* (c) 1982 */
	DRIVER( joustr )	/* (c) 1982 */
	DRIVER( jousty )	/* (c) 1982 */
	DRIVER( bubbles )	/* (c) 1982 */
	DRIVER( bubblesr )	/* (c) 1982 */
	DRIVER( bubblesp )	/* (c) 1982 */
	DRIVER( splat )		/* (c) 1982 */
	DRIVER( sinistar )	/* (c) 1982 */
	DRIVER( sinistarp )	/* (c) 1982 */
	DRIVER( sinistar2 )	/* (c) 1982 */
	DRIVER( playball )	/* (c) 1983 */
	DRIVER( blaster )	/* (c) 1983 */
	DRIVER( blastero )	/* (c) 1983 */
	DRIVER( blasterkit )	/* (c) 1983 */
	DRIVER( spdball )	/* (c) 1985 */
	DRIVER( alienar )	/* (c) 1985 Duncan Brown */
	DRIVER( alienaru )	/* (c) 1985 Duncan Brown */
	DRIVER( mysticm )	/* (c) 1983 */
	DRIVER( tshoot )	/* (c) 1984 */
	DRIVER( inferno )	/* (c) 1984 */
	DRIVER( joust2 )	/* (c) 1986 */
	DRIVER( lottofun )	/* (c) 1987 H.A.R. Management */
	DRIVER( predtors )	/* (c) 1986 prototype */

	/* Capcom games */
	/* The following is a COMPLETE list of the Capcom games up to 1997, as shown on */
	/* their web site. The list is sorted by production date. */
	/* A comprehensive list of Capcom games with board info can be found here: */
	/* http://www.arcadeflyers.com/strider/capcom_list.html */
	DRIVER( vulgus )	/*  5/1984 (c) 1984 */
	DRIVER( vulgusa )	/*  5/1984 (c) 1984 */
	DRIVER( vulgusj )	/*  5/1984 (c) 1984 */
	DRIVER( sonson )	/*  7/1984 (c) 1984 */
	DRIVER( sonsonj )	/*  7/1984 (c) 1984 (Japan) */
	DRIVER( higemaru )	/*  9/1984 (c) 1984 */
	DRIVER( 1942 )		/* 12/1984 (c) 1984 */
	DRIVER( 1942a )		/* 12/1984 (c) 1984 */
	DRIVER( 1942b )		/* 12/1984 (c) 1984 */
	DRIVER( exedexes )	/*  2/1985 (c) 1985 */
	DRIVER( savgbees )	/*  2/1985 (c) 1985 + Memetron license */
	DRIVER( commando )	/*  5/1985 (c) 1985 (World) */
	DRIVER( commandou )	/*  5/1985 (c) 1985 + Data East license (US) */
	DRIVER( commandoj )	/*  5/1985 (c) 1985 (Japan) */
	DRIVER( sinvasn )	/* Europe original? */
	DRIVER( sinvasnb )	/* bootleg */
	DRIVER( gng )		/*  9/1985 (c) 1985 */
	DRIVER( gngb )		/*  9/1985 (c) 1985 */
	DRIVER( gngc )		/*  9/1985 (c) 1985 */
	DRIVER( gngt )		/*  9/1985 (c) 1985 */
	DRIVER( makaimur )	/*  9/1985 (c) 1985 */
	DRIVER( makaimurc )	/*  9/1985 (c) 1985 */
	DRIVER( makaimurg )	/*  9/1985 (c) 1985 */
	DRIVER( gngprincess )		/* Hack */
	DRIVER( gngprincessa )		/* Hack */
	DRIVER( gngprincessaenh )	/* Hack */
	DRIVER( gngprincessb )		/* Hack */
	DRIVER( gngprincessbenh )	/* Hack */
	DRIVER( gngprincessc )		/* Hack */
	DRIVER( gngprincesscenh )	/* Hack */
	DRIVER( gngprincessenh )	/* Hack */
	DRIVER( gngprincesst )		/* Hack */
	DRIVER( gngprincesstenh )	/* Hack */
	DRIVER( makprincess )		/* Hack */
	DRIVER( makprincessb )		/* Hack */
	DRIVER( makprincessbenh )	/* Hack */
	DRIVER( makprincessc )		/* Hack */
	DRIVER( makprincesscenh )	/* Hack */
	DRIVER( makprincessenh )	/* Hack */
	DRIVER( makprincessg )		/* Hack */
	DRIVER( makprincessgenh )	/* Hack */
	DRIVER( gngmaiden )
	DRIVER( gngknight )
	DRIVER( gngmaidena )
	DRIVER( gngknighta )
	DRIVER( gngmaidenb )
	DRIVER( gngknightb )
	DRIVER( gngmaidenc )
	DRIVER( gngknightc )
	DRIVER( gngmaident )
	DRIVER( gngknightt )
	DRIVER( makmaiden )
	DRIVER( makknight )
	DRIVER( makmaidenb )
	DRIVER( makknightb )
	DRIVER( makmaidenc )
	DRIVER( makknightc )
	DRIVER( makmaideng )
	DRIVER( makknightg )
	DRIVER( gngmaidenenh )
	DRIVER( gngknightenh )
	DRIVER( gngmaidenaenh )
	DRIVER( gngknightaenh )
	DRIVER( gngmaidenbenh )
	DRIVER( gngknightbenh )
	DRIVER( gngmaidencenh )
	DRIVER( gngknightcenh )
	DRIVER( gngmaidentenh )
	DRIVER( gngknighttenh )
	DRIVER( makmaidenenh )
	DRIVER( makknightenh )
	DRIVER( makmaidenbenh )
	DRIVER( makknightbenh )
	DRIVER( makmaidencenh )
	DRIVER( makknightcenh )
	DRIVER( makmaidengenh )
	DRIVER( makknightgenh )
	DRIVER( diamrun )	/* (c) 1989 KH Video (NOT A CAPCOM GAME but runs on GnG hardware) */
	DRIVER( gunsmoke )	/* 11/1985 (c) 1985 (World) */
	DRIVER( gunsmokeuc )	/* 11/1985 (c) 1985 + Romstar (US) */
	DRIVER( gunsmokeu )	/* 11/1985 (c) 1985 (US) */
	DRIVER( gunsmokej )	/* 11/1985 (c) 1985 (Japan) */
	DRIVER( sectionz )	/* 12/1985 (c) 1985 */
	DRIVER( sectionza )	/* 12/1985 (c) 1985 */
	DRIVER( trojan )	/*  4/1986 (c) 1986 (US) */
	DRIVER( trojanr )	/*  4/1986 (c) 1986 + Romstar */
	DRIVER( trojanj )	/*  4/1986 (c) 1986 (Japan) */
	DRIVER( srumbler )	/*  9/1986 (c) 1986 */
	DRIVER( srumbler2 )	/*  9/1986 (c) 1986 */
	DRIVER( rushcrsh )	/*  9/1986 (c) 1986 */
	DRIVER( lwings )	/* 11/1986 (c) 1986 */
	DRIVER( lwingsa )	/* 11/1986 (c) 1986 */
	DRIVER( fball )
	DRIVER( lwingsj )	/* 11/1986 (c) 1986 */
	DRIVER( sidearms )	/* 12/1986 (c) 1986 (World) */
	DRIVER( sidearmsur1 )	/* 12/1986 (c) 1986 + Romstar license (US) */
	DRIVER( sidearmsj )	/* 12/1986 (c) 1986 (Japan) */
	DRIVER( turtship )	/* (c) 1988 Philco (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( turtshipj )	/* (c) 1988 Philco (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( turtshipk )	/* (c) 1988 Philco (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( dyger )		/* (c) 1989 Philco (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( dygera )	/* (c) 1989 Philco (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( twinfalc )	/* (c) 1989 Philko (Poara Enterprises license) (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( whizz )		/* (c) 1989 Philco (NOT A CAPCOM GAME but runs on modified Sidearms hardware) */
	DRIVER( avengers )	/*  2/1987 (c) 1987 (US) */
	DRIVER( avengersb )	/*  2/1987 (c) 1987 (US) */
	DRIVER( buraiken )	/*  2/1987 (c) 1987 (Japan) */
	DRIVER( bionicc )	/*  3/1987 (c) 1987 (US) */
	DRIVER( bionicc1 )	/*  3/1987 (c) 1987 (US) */
	DRIVER( bionicc2 )	/*  3/1987 (c) 1987 (US) */
	DRIVER( topsecrt )	/*  3/1987 (c) 1987 (Japan) */
	DRIVER( 1943 )		/*  6/1987 (c) 1987 (US) */
	DRIVER( 1943u )		/*  6/1987 (c) 1987 (US) */
	DRIVER( 1943jah )	/*  6/1987 (c) 1987 (Japan) */
	DRIVER( blktiger )	/*  8/1987 (c) 1987 (US) */
	DRIVER( blktigerb1 )	/* bootleg */
	DRIVER( blkdrgon )	/*  8/1987 (c) 1987 (Japan) */
	DRIVER( blkdrgonb )	/* bootleg, hacked to say Black Tiger */
	DRIVER( sf )		/*  8/1987 (c) 1987 (World) */
	DRIVER( sfan )		/*  8/1987 (c) 1987 (World) */
	DRIVER( sfj )		/*  8/1987 (c) 1987 (Japan) */
	DRIVER( sfp )		/*  8/1987 (c) 1987 */
	DRIVER( supduck )
	DRIVER( tigeroad )	/* 11/1987 (c) 1987 + Romstar (US) */
	DRIVER( tigeroadu )	/* 11/1987 (c) 1987 + Romstar (US) */
	DRIVER( toramich )	/* 11/1987 (c) 1987 (Japan) */
	DRIVER( tigeroadb )	/* bootleg */
	DRIVER( f1dream )	/*  4/1988 (c) 1988 + Romstar */
	DRIVER( f1dreama )	/*  4/1988 (c) 1988 + Romstar */
	DRIVER( f1dreamb )	/* bootleg */
	DRIVER( 1943kai )	/*  6/1988 (c) 1987 (Japan) */
	DRIVER( lastduel )	/*  7/1988 (c) 1988 (US) */
	DRIVER( lastduelo )	/*  7/1988 (c) 1988 (US) */
	DRIVER( lastduelb )	/* bootleg */
	DRIVER( madgear )	/*  2/1989 (c) 1989 (US) */
	DRIVER( madgearj )	/*  2/1989 (c) 1989 (Japan) */
	DRIVER( ledstorm )	/*  2/1989 (c) 1989 (US) */
	DRIVER( leds2011 )     /*  2/1988 (c) 1988 (World) */
	/* 3/1989 Dokaben (baseball) - see below among "Mitchell" games */
	/* 8/1989 Dokaben 2 (baseball) - see below among "Mitchell" games */
	/* 10/1989 Capcom Baseball - see below among "Mitchell" games */
	/* 11/1989 Capcom World - see below among "Mitchell" games */
	/* 3/1990 Adventure Quiz 2 Hatena no Dai-Bouken - see below among "Mitchell" games */
	/* 1/1991 Quiz Tonosama no Yabou - see below among "Mitchell" games */
	/* 4/1991 Ashita Tenki ni Naare (golf) - see below among "Mitchell" games */
	/* 5/1991 Ataxx - see below among "Leland" games */
	/* 6/1991 Quiz Sangokushi - see below among "Mitchell" games */
	/* 10/1991 Block Block - see below among "Mitchell" games */
	/* 6/1995 Street Fighter - the Movie - see below among "Incredible Technologies" games */


	/* Capcom CPS1 games */
	DRIVER( forgottn )	/*  7/1988 (c) 1988 (US) */
	DRIVER( forgottnua )	/*  7/1988 (c) 1988 (US) */
	DRIVER( lostwrld )	/*  7/1988 (c) 1988 (Japan) */
	DRIVER( ghouls )	/* 12/1988 (c) 1988 (World) */
	DRIVER( ghoulsu )	/* 12/1988 (c) 1988 (US) */
	DRIVER( daimakai )	/* 12/1988 (c) 1988 (Japan) */
	DRIVER( strider )	/*  3/1989 (c) 1989 (not explicitly stated but should be US) */
	DRIVER( striderua )	/*  3/1989 (c) 1989 (not explicitly stated but should be US) */
	DRIVER( striderjr )	/*  3/1989 (c) 1989 */
	DRIVER( striderj )	/*  3/1989 (c) 1989 */
	DRIVER( dynwar )	/*  4/1989 (c) 1989 (World) */
	DRIVER( dynwarj )	/*  4/1989 (c) 1989 (Japan) */
	DRIVER( willow )	/*  6/1989 (c) 1989 (US) */
	DRIVER( willowu )	/*  6/1989 (c) 1989 (US) */
	DRIVER( willowj )	/*  6/1989 (c) 1989 (Japan) */
	DRIVER( willowuo )	/*  6/1989 (c) 1989 (Japan) */
	DRIVER( unsquad )	/*  8/1989 (c) 1989 */
	DRIVER( area88 )	/*  8/1989 (c) 1989 */
	DRIVER( ffight )	/* 12/1989 (c) (World) */
	DRIVER( ffightua )	/* 12/1989 (c) (US)    */
	DRIVER( ffightuc )	/* 12/1989 (c) (US)    */
	DRIVER( ffightj )	/* 12/1989 (c) (Japan) */
	DRIVER( ffightj1 )	/* 12/1989 (c) (Japan) */
	DRIVER( ffightae )	/* 12/1989 (c) 1989 (World) 3P */
	DRIVER( 1941 )		/*  2/1990 (c) 1990 (World) */
	DRIVER( 1941r1 )	/*  2/1990 (c) 1990 (World) */
	DRIVER( 1941j )		/*  2/1990 (c) 1990 (Japan) */
	DRIVER( 1943mii )       /*  6/1987 (c) 1987 (US) */
	DRIVER( mercs )		/* 02/03/1990 (c) 1990 (World) */
	DRIVER( mercsur1 )	/* 02/03/1990 (c) 1990 (US)    */
	DRIVER( mercsu )	/* 08/06/1990 (c) 1990 (US)    */
	DRIVER( mercsj )	/* 02/03/1990 (c) 1990 (Japan) */
	DRIVER( mtwins )	/* 19/06/1990 (c) 1990 (World) */
	DRIVER( chikij )	/* 19/06/1990 (c) 1990 (Japan) */
	DRIVER( msword )	/* 25/07/1990 (c) 1990 (World) */
	DRIVER( mswordr1 )	/* 23/06/1990 (c) 1990 (World) */
	DRIVER( mswordu )	/* 25/07/1990 (c) 1990 (US)    */
	DRIVER( mswordj )	/* 23/06/1990 (c) 1990 (Japan) */
	DRIVER( cawing )	/* 12/10/1990 (c) 1990 (World) */
	DRIVER( cawingr1 )	/* 09/10/1990 (c) 1990 (World) */
	DRIVER( cawingur1 )	/* 12/10/1990 (c) 1990 (US) */
	DRIVER( cawingj )	/* 12/10/1990 (c) 1990 (Japan) */
	DRIVER( nemo )		/* 30/11/1990 (c) 1990 (World) */
	DRIVER( nemoj )		/* 20/11/1990 (c) 1990 (Japan) */
	DRIVER( sf2 )		/* 22/05/1991 (c) 1991 (World) */
	DRIVER( sf2eb )		/* 14/02/1991 (c) 1991 (World) */
	DRIVER( sf2ua )		/* 06/02/1991 (c) 1991 (US)    */
	DRIVER( sf2ub )		/* 14/02/1991 (c) 1991 (US)    */
	DRIVER( sf2ud )		/* 18/03/1991 (c) 1991 (US)    */
	DRIVER( sf2ue )		/* 28/02/1991 (c) 1991 (US)    */
	DRIVER( sf2uf )		/* 11/04/1991 (c) 1991 (US)    */
	DRIVER( sf2ui )		/* 22/05/1991 (c) 1991 (US)    */
	DRIVER( sf2uk )		/* 01/11/1991 (c) 1991 (US)    */
	DRIVER( sf2j )		/* 10/12/1991 (c) 1991 (Japan) */
	DRIVER( sf2ja )		/* 14/02/1991 (c) 1991 (Japan) */
	DRIVER( sf2jc )		/* 06/03/1991 (c) 1991 (Japan) */
	DRIVER( 3wonders )	/* 20/05/1991 (c) 1991 (World) */
	DRIVER( 3wondersu )	/* 20/05/1991 (c) 1991 (US)    */
	DRIVER( wonder3 )	/* 20/05/1991 (c) 1991 (Japan) */
	DRIVER( kod )		/* 11/07/1991 (c) 1991 (World) */
	DRIVER( kodr1 )		/* 11/07/1991 (c) 1991 (World) */
	DRIVER( kodu )		/* 10/09/1991 (c) 1991 (US)    */
	DRIVER( kodj )		/* 05/08/1991 (c) 1991 (Japan) */
	DRIVER( kodb )		/* bootleg */
	DRIVER( captcomm )	/* 14/10/1991 (c) 1991 (World) */
	DRIVER( captcommr1 )	/* 14/10/1991 (c) 1991 (World) */
	DRIVER( captcommu )	/* 28/ 9/1991 (c) 1991 (US)    */
	DRIVER( captcommj )	/* 02/12/1991 (c) 1991 (Japan) */
	DRIVER( knights )	/* 27/11/1991 (c) 1991 (World) */
	DRIVER( knightsu )	/* 27/11/1991 (c) 1991 (US)    */
	DRIVER( knightsj )	/* 27/11/1991 (c) 1991 (Japan) */
	DRIVER( sf2ce )		/* 13/03/1992 (c) 1992 (World) */
	DRIVER( sf2ceea )	/* 13/03/1992 (c) 1992 (World) */
	DRIVER( sf2ceua )	/* 13/03/1992 (c) 1992 (US)    */
	DRIVER( sf2ceub )	/* 13/05/1992 (c) 1992 (US)    */
	DRIVER( sf2ceuc )	/* 03/08/1992 (c) 1992 (US)    */
	DRIVER( sf2cejb )	/* 13/05/1992 (c) 1992 (Japan) */
	DRIVER( sf2rb )		/* hack */
	DRIVER( sf2rb2 )	/* hack */
	DRIVER( sf2red )	/* hack */
	DRIVER( sf2v004 )	/* hack */
	DRIVER( sf2accp2 )	/* hack */
	DRIVER( sf2m1 )		/* hack */
	DRIVER( sf2m2 )		/* hack */
	DRIVER( sf2m3 )		/* hack */
	DRIVER( sf2m4 )		/* hack */
	DRIVER( sf2m5 )		/* hack */
	DRIVER( sf2m6 )		/* hack */
	DRIVER( sf2m7 )		/* hack */
	DRIVER( sf2yyc )	/* hack */
	DRIVER( sf2koryu )	/* hack */
	DRIVER( sf2mix )
	DRIVER( varth )		/* 14/07/1992 (c) 1992 (World) */
	DRIVER( varthr1 )	/* 12/06/1992 (c) 1992 (World) */
	DRIVER( varthu )	/* 12/06/1992 (c) 1992 (US) */
	DRIVER( varthj )	/* 14/07/1992 (c) 1992 (Japan) */
	DRIVER( cworld2j )	/* 11/06/1992 (QUIZ 5) (c) 1992 (Japan) */
	DRIVER( wof )		/* 02/10/1992 (c) 1992 (World) (CPS1 + QSound) */
	DRIVER( wofr1 )		/* 02/10/1992 (c) 1992 (World) (CPS1 + QSound) */
	DRIVER( wofa )		/* 05/10/1992 (c) 1992 (Asia)  (CPS1 + QSound) */
	DRIVER( wofu )		/* 31/10/1992 (c) 1992 (US) (CPS1 + QSound) */
	DRIVER( wofj )		/* 31/10/1992 (c) 1992 (Japan) (CPS1 + QSound) */
	DRIVER( sf2hf )		/* 09/12/1992 (c) 1992 (World) */
	DRIVER( sf2hfu )	/* 09/12/1992 (c) 1992 (US)    */
	DRIVER( sf2hfj )	/* 09/12/1992 (c) 1992 (Japan) */
	DRIVER( dino )		/* 01/02/1993 (c) 1993 (World) (CPS1 + QSound) */
	DRIVER( dinou )		/* 01/02/1993 (c) 1993 (US)    (CPS1 + QSound) */
	DRIVER( dinoj )		/* 01/02/1993 (c) 1993 (Japan) (CPS1 + QSound) */
	DRIVER( punisher )	/* 22/04/1993 (c) 1993 (World) (CPS1 + QSound) */
	DRIVER( punisheru )	/* 22/04/1993 (c) 1993 (US)    (CPS1 + QSound) */
	DRIVER( punisherj )	/* 22/04/1993 (c) 1993 (Japan) (CPS1 + QSound) */
	DRIVER( slammast )	/* 13/07/1993 (c) 1993 (World) (CPS1 + QSound) */
	DRIVER( slammastu )	/* 13/07/1993 (c) 1993 (US)    (CPS1 + QSound) */
	DRIVER( mbomberj )	/* 13/07/1993 (c) 1993 (Japan) (CPS1 + QSound) */
	DRIVER( mbombrd )	/* 06/12/1993 (c) 1993 (World) (CPS1 + QSound) */
	DRIVER( mbombrdj )	/* 06/12/1993 (c) 1993 (Japan) (CPS1 + QSound) */
	DRIVER( ganbare )
	DRIVER( mpumpkin )
	DRIVER( pnickj )	/* 08/06/1994 (c) 1994 Compile + Capcom license (Japan) not listed on Capcom's site */
	DRIVER( qad )		/* 01/07/1992 (c) 1992 (US)    */
	DRIVER( qadjr )		/* 21/09/1994 (c) 1994 (Japan) */
	DRIVER( qtono2j )	/* 23/01/1995 (c) 1995 (Japan) */
	DRIVER( pang3 )		/* 11/05/1995 (c) 1995 Mitchell (Euro) not listed on Capcom's site */
	DRIVER( pang3b )	/* 11/05/1995 (c) 1995 Mitchell (Euro) not listed on Capcom's site */
	DRIVER( pang3j )	/* 11/05/1995 (c) 1995 Mitchell (Japan) not listed on Capcom's site */
	DRIVER( megaman )	/* 06/10/1995 (c) 1995 (Asia)  */
	DRIVER( megamana )	/* 06/10/1995 (c) 1995 (Asia)  */
	DRIVER( rockmanj )	/* 22/09/1995 (c) 1995 (Japan) */

	DRIVER( fcrash )	/* bootleg of Final Fight */

	/* CPS1 Prototype */
	DRIVER( gulunpa )   /* (c) 1993 (prototype) */

	/* Capcom CPS2 games */
	/* list completed by CPS2Shock */
	/* http://cps2shock.retrogames.com */
	DRIVER( ssf2 )
	DRIVER( ssf2r1 )
	DRIVER( ssf2u )
	DRIVER( ssf2us2 )
	DRIVER( ssf2a )
	DRIVER( ssf2ar1 )
	DRIVER( ssf2j )
	DRIVER( ssf2jr1 )
	DRIVER( ssf2jr2 )
	DRIVER( ssf2h )
	DRIVER( ssf2tb )
	DRIVER( ssf2tbr1 )
	DRIVER( ssf2tbu )
	DRIVER( ssf2tbj )
	DRIVER( ssf2tbj1 )
	DRIVER( ssf2tba )
	DRIVER( ssf2tbh )
	DRIVER( ecofghtr )
	DRIVER( ecofghtru )
	DRIVER( ecofghtru1 )
	DRIVER( uecology )
	DRIVER( ecofghtra )
	DRIVER( ecofghtrh )
	DRIVER( ddtod )
	DRIVER( ddtodr1 )
	DRIVER( ddtodu )
	DRIVER( ddtodur1 )
	DRIVER( ddtodj )
	DRIVER( ddtodjr1 )
	DRIVER( ddtodjr2 )
	DRIVER( ddtoda )
	DRIVER( ddtodar1 )
	DRIVER( ddtodh )
	DRIVER( ddtodhr1 )
	DRIVER( ddtodhr2 )
	DRIVER( ssf2t )
	DRIVER( ssf2ta )
	DRIVER( ssf2th )
	DRIVER( ssf2tu )
	DRIVER( ssf2tur1 )
	DRIVER( ssf2xj )
	DRIVER( ssf2xjr1 )
	DRIVER( ssf2xjr1r )
	DRIVER( avsp )
	DRIVER( avspu )
	DRIVER( avspj )
	DRIVER( avspa )
	DRIVER( avsph )
	DRIVER( dstlk )
	DRIVER( dstlku )
	DRIVER( dstlkur1 )
	DRIVER( dstlka )
	DRIVER( dstlkh )
	DRIVER( vampj )
	DRIVER( vampja )
	DRIVER( vampjr1 )
	DRIVER( ringdest )
	DRIVER( ringdesta )
	DRIVER( ringdesth )
	DRIVER( ringdestb )
	DRIVER( smbomb )
	DRIVER( smbombr1 )
	DRIVER( armwar )
	DRIVER( armwarr1 )
	DRIVER( armwaru )
	DRIVER( armwaru1 )
	DRIVER( armwarb )
	DRIVER( pgear )
	DRIVER( pgearr1 )
	DRIVER( armwara )
	DRIVER( armwarar1 )
	DRIVER( xmcota )
	DRIVER( xmcotar1 )
	DRIVER( xmcotau )
	DRIVER( xmcotab )
	DRIVER( xmcotah )
	DRIVER( xmcotahr1 )
	DRIVER( xmcotaj )
	DRIVER( xmcotaj1 )
	DRIVER( xmcotaj2 )
	DRIVER( xmcotaj3 )
	DRIVER( xmcotajr )
	DRIVER( xmcotaa )
	DRIVER( xmcotaar1 )
	DRIVER( xmcotaar2 )
	DRIVER( nwarr )
	DRIVER( nwarru )
	DRIVER( nwarrh )
	DRIVER( nwarrb )
	DRIVER( nwarra )
	DRIVER( vhuntj )
	DRIVER( vhuntjr1s )
	DRIVER( vhuntjr1 )
	DRIVER( vhuntjr2 )
	DRIVER( cybots )
	DRIVER( cybotsu )
	DRIVER( cybotsj )
	DRIVER( sfa )
	DRIVER( sfar1 )
	DRIVER( sfar2 )
	DRIVER( sfar3 )
	DRIVER( sfau )
	DRIVER( sfza )
	DRIVER( sfzar1 )
	DRIVER( sfzj )
	DRIVER( sfzjr1 )
	DRIVER( sfzjr2 )
	DRIVER( sfzh )
	DRIVER( sfzhr1 )
	DRIVER( sfzb )
	DRIVER( sfzbr1 )
	DRIVER( mmancp2u )
	DRIVER( mmancp2ur1 )
	DRIVER( mmancp2ur2 )
	DRIVER( rmancp2j )
	DRIVER( msh )
	DRIVER( mshu )
	DRIVER( mshj )
	DRIVER( mshjr1 )
	DRIVER( msha )
	DRIVER( mshh )
	DRIVER( mshb )
	DRIVER( mshbr1 )
	DRIVER( 19xx )
	DRIVER( 19xxu )
	DRIVER( 19xxa )
	DRIVER( 19xxar1 )
	DRIVER( 19xxj )
	DRIVER( 19xxjr1 )
	DRIVER( 19xxjr2 )
	DRIVER( 19xxh )
	DRIVER( 19xxb )
	DRIVER( ddsom )
	DRIVER( ddsomr1 )
	DRIVER( ddsomr2 )
	DRIVER( ddsomr3 )
	DRIVER( ddsomu )
	DRIVER( ddsomur1 )
	DRIVER( ddsomj )
	DRIVER( ddsomjr1 )
	DRIVER( ddsomjr2 )
	DRIVER( ddsoma )
	DRIVER( ddsomar1 )
	DRIVER( ddsomh )
	DRIVER( ddsomb )
	DRIVER( sfa2 )
	DRIVER( sfa2u )
	DRIVER( sfa2ur1 )
	DRIVER( sfz2j )
	DRIVER( sfz2jr1 )
	DRIVER( sfz2a )
	DRIVER( sfz2b )
	DRIVER( sfz2br1 )
	DRIVER( sfz2h )
	DRIVER( sfz2n )
	DRIVER( sfz2al )
	DRIVER( sfz2alr1 )
	DRIVER( sfz2alj )
	DRIVER( sfz2alh )
	DRIVER( sfz2alb )
	DRIVER( spf2t )
	DRIVER( spf2tu )
	DRIVER( spf2xj )
	DRIVER( spf2ta )
	DRIVER( spf2th )
	DRIVER( spf2xpri )
	DRIVER( fixfelc2 )
	DRIVER( megaman2 )
	DRIVER( megaman2a )
	DRIVER( rockman2j )
	DRIVER( megaman2h )
	DRIVER( qndream )
	DRIVER( xmvsf )
	DRIVER( xmvsfr1 )
	DRIVER( xmvsfu )
	DRIVER( xmvsfur1 )
	DRIVER( xmvsfur2 )
	DRIVER( xmvsfj )
	DRIVER( xmvsfjr1 )
	DRIVER( xmvsfjr2 )
	DRIVER( xmvsfjr3 )
	DRIVER( xmvsfjr4 )
	DRIVER( xmvsfa )
	DRIVER( xmvsfar1 )
	DRIVER( xmvsfar2 )
	DRIVER( xmvsfar3 )
	DRIVER( xmvsfh )
	DRIVER( xmvsfb )
	DRIVER( batcir )
	DRIVER( batcira )
	DRIVER( batcirj )
	DRIVER( vsav )
	DRIVER( vsavu )
	DRIVER( vsavj )
	DRIVER( vsava )
	DRIVER( vsavh )
	DRIVER( vsavb )
	DRIVER( mshvsf )
	DRIVER( mshvsfu )
	DRIVER( mshvsfu1 )
	DRIVER( mshvsfj )
	DRIVER( mshvsfj1 )
	DRIVER( mshvsfj2 )
	DRIVER( mshvsfh )
	DRIVER( mshvsfa )
	DRIVER( mshvsfa1 )
	DRIVER( mshvsfb )
	DRIVER( mshvsfb1 )
	DRIVER( csclub )
	DRIVER( csclub1 )
	DRIVER( cscluba )
	DRIVER( csclubj )
	DRIVER( csclubjy )
	DRIVER( csclubh )
	DRIVER( sgemf )
	DRIVER( pfghtj )
	DRIVER( sgemfa )
	DRIVER( sgemfh )
	DRIVER( vhunt2 )
	DRIVER( vhunt2r1 )
	DRIVER( vsav2 )
	DRIVER( vsav2e )	/* bootleg, Darkstalkers 3 (Vampire Savior 2 full roster English bootleg) */
	DRIVER( mvsc )
	DRIVER( mvscr1 )
	DRIVER( mvscu )
	DRIVER( mvscur1 )
	DRIVER( mvscj )
	DRIVER( mvscjr1 )
	DRIVER( mvscjsing )
	DRIVER( mvsca )
	DRIVER( mvscar1 )
	DRIVER( mvsch )
	DRIVER( mvscb )
	DRIVER( sfa3 )
	DRIVER( sfa3u )
	DRIVER( sfa3ur1 )
	DRIVER( sfa3us )
	DRIVER( sfa3h )
	DRIVER( sfa3hr1 )
	DRIVER( sfa3b )
	DRIVER( sfz3j )
	DRIVER( sfz3jr1 )
	DRIVER( sfz3jr2 )
	DRIVER( sfz3a )
	DRIVER( sfz3ar1 )
	DRIVER( sfz3mix )	/* hack, Zero800 CPS2Turbo */
	DRIVER( jyangoku )
	DRIVER( hsf2 )
	DRIVER( hsf2a )
	DRIVER( hsf2j )
	DRIVER( hsf2j1 )
	DRIVER( hsf2j2 )
	DRIVER( gigawing )
	DRIVER( gigawingj )
	DRIVER( gigawinga )
	DRIVER( gigawingh )
	DRIVER( gigawingb )
	DRIVER( mmatrix )
	DRIVER( mmatrixa )
	DRIVER( mmatrixj )
	DRIVER( mpang )
	DRIVER( mpangr1 )
	DRIVER( mpangu )
	DRIVER( mpangj )
	DRIVER( mpanga )
	DRIVER( pzloop2 )
	DRIVER( pzloop2j )
	DRIVER( pzloop2jr1 )
	DRIVER( choko )
	DRIVER( dimahoo )
	DRIVER( dimahoou )
	DRIVER( gmahou )
	DRIVER( 1944 )
	DRIVER( 1944j )
	DRIVER( 1944u )
	DRIVER( progear )
	DRIVER( progearu )
	DRIVER( progearj )
	DRIVER( progeara )

	/* Capcom CPS3 games */
	DRIVER( redearth )
	DRIVER( redearthn )
	DRIVER( redearthnr1 )
	DRIVER( redearthr1 )
	DRIVER( warzard )
	DRIVER( warzardr1 )
	DRIVER( sfiii )
	DRIVER( sfiiia )
	DRIVER( sfiiih )
	DRIVER( sfiiij )
	DRIVER( sfiiin )
	DRIVER( sfiiina )
	DRIVER( sfiiiu )
	DRIVER( sfiii2 )
	DRIVER( sfiii2h )
	DRIVER( sfiii2j )
	DRIVER( sfiii2n )
	DRIVER( jojo )
	DRIVER( jojoa )
	DRIVER( jojoar1 )
	DRIVER( jojoar2 )
	DRIVER( jojoj )
	DRIVER( jojojr1 )
	DRIVER( jojojr2 )
	DRIVER( jojon )
	DRIVER( jojonr1 )
	DRIVER( jojonr2 )
	DRIVER( jojor1 )
	DRIVER( jojor2 )
	DRIVER( jojou )
	DRIVER( jojour1 )
	DRIVER( jojour2 )
	DRIVER( sfiii3 )
	DRIVER( sfiii3j )
	DRIVER( sfiii3jr1 )
	DRIVER( sfiii3n )
	DRIVER( sfiii3na )
	DRIVER( sfiii3nar1 )
	DRIVER( sfiii3nr1 )
	DRIVER( sfiii3r1 )
	DRIVER( sfiii3u )
	DRIVER( sfiii3ur1 )
	DRIVER( jojoba )
	DRIVER( jojobajr1 )
	DRIVER( jojobajr2 )
	DRIVER( jojoban )
	DRIVER( jojobaner1 )
	DRIVER( jojobaner2 )
	DRIVER( jojobanr1 )
	DRIVER( jojobanr2 )
	DRIVER( jojobar1 )
	DRIVER( jojobar2 )
	DRIVER( sfiii4n )	/* 2013 Street Fighter 3: Third Strike (4rd Arrange Edition) */

	/* Capcom ZN1 */
	DRIVER( coh1000c )
	DRIVER( ts2 )	/* Battle Arena Toshinden 2 (Europe 951124) */
	DRIVER( ts2u )	/* Battle Arena Toshinden 2 (USA 951124) */
	DRIVER( ts2ua )	/* Battle Arena Toshinden 2 (USA 951124, 32Mb mask ROMs) */
	DRIVER( ts2j )	/* Battle Arena Toshinden 2 (Japan 951124) */
	DRIVER( ts2ja )	/* Battle Arena Toshinden 2 (Japan 951124, 32Mb mask ROMs) */
	DRIVER( starglad )	/* Star Gladiator Episode I: Final Crusade (USA 960627) */
	DRIVER( stargladj )	/* Star Gladiator Episode I: Final Crusade (Japan 960627) */
	DRIVER( glpracr )	/* Gallop Racer (English Ver 10.17.K) */
	DRIVER( glpracrj )	/* Gallop Racer (Japanese Ver 9.01.12) */
	DRIVER( sfex )	/* Street Fighter EX (Europe 961219) */
	DRIVER( sfexu )	/* Street Fighter EX (USA 961219) */
	DRIVER( sfexa )	/* Street Fighter EX (Asia 961219) */
	DRIVER( sfexj )	/* Street Fighter EX (Japan 961130) */
	DRIVER( sfexp )	/* Street Fighter EX Plus (USA 970407) */
	DRIVER( sfexpu1 )	/* Street Fighter EX Plus (USA 970311) */
	DRIVER( sfexpj )	/* Street Fighter EX Plus (Japan 970407) */
	DRIVER( sfexpj1 )	/* Street Fighter EX Plus (Japan 970311) */

	/* Capcom ZN2 */
	DRIVER( coh3002c )
	DRIVER( rvschool )	/* Rival Schools: United By Fate (Europe 971117) */
	DRIVER( rvschoolu )	/* Rival Schools: United By Fate (USA 971117) */
	DRIVER( rvschoola )	/* Rival Schools: United By Fate (Asia 971117) */
	DRIVER( jgakuen )	/* Shiritsu Justice Gakuen: Legion of Heroes (Japan 971216) */
	DRIVER( jgakuen1 )	/* Shiritsu Justice Gakuen: Legion of Heroes (Japan 971117) */
	DRIVER( sfex2 )	/* Street Fighter EX2 (Europe 980312) */
	DRIVER( sfex2u )	/* Street Fighter EX2 (USA 980526) */
	DRIVER( sfex2u1 )	/* Street Fighter EX2 (USA 980312) */
	DRIVER( sfex2a )	/* Street Fighter EX2 (Asia 980312) */
	DRIVER( sfex2h )	/* Street Fighter EX2 (Hispanic 980312) */
	DRIVER( sfex2j )	/* Street Fighter EX2 (Japan 980312) */
	DRIVER( plsmaswd )	/* Plasma Sword: Nightmare of Bilstein (USA 980316) */
	DRIVER( plsmaswda )	/* Plasma Sword: Nightmare of Bilstein (Asia 980316) */
	DRIVER( stargld2 )	/* Star Gladiator 2: Nightmare of Bilstein (Japan 980316) */
	DRIVER( tgmj )	/* Tetris: The Grand Master (Japan 980710) */
	DRIVER( techromn )	/* Tech Romancer (Europe 980914) */
	DRIVER( techromnu )	/* Tech Romancer (USA 980914) */
	DRIVER( techromna )	/* Tech Romancer (Asia 980914) */
	DRIVER( kikaioh )	/* Choukou Senki Kikaioh (Japan 980914) */
	DRIVER( sfex2p )	/* Street Fighter EX2 Plus (Europe 990611) */
	DRIVER( sfex2pu )	/* Street Fighter EX2 Plus (USA 990611) */
	DRIVER( sfex2pa )	/* Street Fighter EX2 Plus (Asia 990611) */
	DRIVER( sfex2ph )	/* Street Fighter EX2 Plus (Hispanic 990611) */
	DRIVER( sfex2pj )	/* Street Fighter EX2 Plus (Japan 990611) */
	DRIVER( strider2 )	/* Strider 2 (Europe 991213) */
	DRIVER( strider2u )	/* Strider 2 (USA 991213) */
	DRIVER( strider2a )	/* Strider 2 (Asia 991213) */
	DRIVER( shiryu2 )	/* Strider Hiryu 2 (Japan 991213) */

	/* Tecmo ZN1 */
	DRIVER( coh1002m )
	DRIVER( glpracr2 )	/* Gallop Racer 2 (Export) */
	DRIVER( glpracr2j )	/* Gallop Racer 2 (Japan) */
	DRIVER( glpracr2l )	/* Gallop Racer 2 Link HW (Japan) */
	DRIVER( doapp )	/* Dead Or Alive ++ (Japan/USA/Export) */
	DRIVER( doappk )	/* Dead Or Alive ++ (Korea) */
	DRIVER( cbaj )	/* Cool Boarders Arcade Jam (Export) */
	DRIVER( cbajbl )	/* Cool Boarders Arcade Jam (Export bootleg) */
	DRIVER( shngmtkb )	/* Shanghai Matekibuyuu (Japan) */
	DRIVER( tondemo )	/* Tondemo Crisis (Japan) */
	DRIVER( glpracr3 )	/* Gallop Racer 3 (Export) */
	DRIVER( glpracr3j )	/* Gallop Racer 3 (Japan) */
	DRIVER( flamegun )	/* Flame Gunner (Export) */
	DRIVER( flamegunj )	/* Flame Gunner (Japan) */
	DRIVER( lpadv )	/* Logic Pro Adventure (Japan) */
	DRIVER( tblkkuzu )	/* The Block Kuzushi (Japan) */
	DRIVER( 1on1gov )	/* 1 on 1 Government (Japan) */
	DRIVER( twcupmil )	/* Tecmo World Cup Millennium (Japan) */
	DRIVER( mfjump )	/* Monster Farm Jump (Japan) */
	DRIVER( brvblade )	/* Brave Blade (World) */
	DRIVER( brvbladeu )	/* Brave Blade (USA) */
	DRIVER( brvbladea )	/* Brave Blade (Asia) */
	DRIVER( brvbladej )	/* Brave Blade (Japan) */

	/* Atlus ZN1 */
	DRIVER( coh1001l )
	DRIVER( hvnsgate )	/* Heaven's Gate */

	/* PS Arcade 95 */
	DRIVER( coh1002e )
	DRIVER( beastrzr )	/* Beastorizer (USA, Sep 22 1997) */
	DRIVER( beastrzra )	/* Beastorizer (USA, Jun 21 1997) */
	DRIVER( bldyroar )	/* Bloody Roar (Japan, Jun 21 1997) */
	DRIVER( beastrzrb )	/* Beastorizer (USA bootleg) */
	DRIVER( bldyror2 )	/* Bloody Roar 2 (World) */
	DRIVER( bldyror2u )	/* Bloody Roar 2 (USA) */
	DRIVER( bldyror2a )	/* Bloody Roar 2 (Asia) */
	DRIVER( bldyror2j )	/* Bloody Roar 2 (Japan) */

	/* Atari PSX */
	DRIVER( coh1000w )
	DRIVER( primrag2 )	/* Primal Rage II (Test Version 0.36a) */

	/* Acclaim PSX */
	DRIVER( coh1000a )
	DRIVER( nbajamex )	/* NBA Jam Extreme (ver. 1.10I) */
	DRIVER( nbajamexa )	/* NBA Jam Extreme (ver. 1.04) */
	DRIVER( jdredd )	/* Judge Dredd (Rev C Dec. 17 1997) */
	DRIVER( jdreddb )	/* Judge Dredd (Rev B Nov. 26 1997) */

	/* Video System ZN1 */
	DRIVER( coh1002v )
	DRIVER( aerofgts )	/* Aero Fighters Special (USA) */
	DRIVER( aerofgtst )	/* Aero Fighters Special (Taiwan) */
	DRIVER( sncwgltd )	/* Sonic Wings Limited (Japan) */

	/* Taito FX1 */
	DRIVER( coh1000t )
	DRIVER( sfchamp )	/* Super Football Champ (Ver 2.5O) */
	DRIVER( sfchampo )	/* Super Football Champ (Ver 2.4O) */
	DRIVER( sfchampu )	/* Super Football Champ (Ver 2.4A) */
	DRIVER( sfchampj )	/* Super Football Champ (Ver 2.4J) */
	DRIVER( psyforce )	/* Psychic Force (Ver 2.4O) */
	DRIVER( psyforcej )	/* Psychic Force (Ver 2.4J) */
	DRIVER( psyforcex )	/* Psychic Force EX (Ver 2.0J) */
	DRIVER( mgcldate )	/* Magical Date / Magical Date - Dokidoki Kokuhaku Daisakusen (Ver 2.02J) */
	DRIVER( mgcldtex )	/* Magical Date EX / Magical Date - Sotsugyou Kokuhaku Daisakusen (Ver 2.01J) */
	DRIVER( raystorm )	/* Ray Storm (Ver 2.06A) */
	DRIVER( raystormo )	/* Ray Storm (Ver 2.05O) */
	DRIVER( raystormu )	/* Ray Storm (Ver 2.05A) */
	DRIVER( raystormj )	/* Ray Storm (Ver 2.05J) */
	DRIVER( ftimpact )	/* Fighters' Impact (Ver 2.02O) */
	DRIVER( ftimpactu )	/* Fighters' Impact (Ver 2.02A) */
	DRIVER( ftimpactj )	/* Fighters' Impact (Ver 2.02J) */
	DRIVER( ftimpcta )	/* Fighters' Impact A (Ver 2.00J) */
	DRIVER( gdarius )	/* G-Darius (Ver 2.02O) */
	DRIVER( gdariusu )	/* G-Darius (Ver 2.02A) */
	DRIVER( gdariusj )	/* G-Darius (Ver 2.01J) */
	DRIVER( gdarius2 )	/* G-Darius Ver.2 (Ver 2.03J) */

	/* Taito G-NET */
	DRIVER( coh3002t )
	DRIVER( coh1002t )
	DRIVER( chaoshea )	/* Chaos Heat (V2.09O 1998/10/02 17:00) */
	DRIVER( chaosheaj )	/* Chaos Heat (V2.08J 1998/09/25 17:00) */
	DRIVER( raycris )	/* Ray Crisis (V2.03O 1998/11/15 15:43) */
	DRIVER( raycrisj )	/* Ray Crisis (V2.03J 1998/11/15 15:43) */
	DRIVER( spuzbobl )	/* Super Puzzle Bobble (V2.05O 1999/2/24 18:00) */
	DRIVER( spuzboblj )	/* Super Puzzle Bobble (V2.04J 1999/2/17 02:10) */
	DRIVER( gobyrc )	/* Go By RC (V2.03O 1999/05/25 13:31) */
	DRIVER( rcdego )	/* RC De Go (V2.03J 1999/05/22 19:29) */
	DRIVER( flipmaze )	/* Flip Maze (V2.04J 1999/09/02 20:00) */
	DRIVER( mawasunda )	/* Mawasunda!! (V2.08J 2000/02/01 11:02:54) */
	DRIVER( shikigam )	/* Shikigami no Shiro (V2.03J 2001/08/07 18:11) */
	DRIVER( shikigama )	/* Shikigami no Shiro - internal build (V1.02J 2001/09/27 18:45) */
	DRIVER( sianniv )	/* Space Invaders Anniversary (V2.02J 2003/09/12 20:00) */
	DRIVER( kollon )	/* Kollon (V2.04JA 2003/11/01 12:00) */
	DRIVER( kollonc )	/* Kollon (V2.04JC 2003/11/01 12:00) */
	DRIVER( otenamih )	/* Otenami Haiken (V2.04J 1999/02/01 18:00:00) */
	DRIVER( psyvaria )	/* Psyvariar -Medium Unit- (V2.02O 2000/02/22 13:00) */
	DRIVER( psyvarij )	/* Psyvariar -Medium Unit- (V2.04J 2000/02/15 11:00) */
	DRIVER( psyvarrv )	/* Psyvariar -Revision- (V2.04J 2000/08/11 22:00) */
	DRIVER( zokuoten )	/* Zoku Otenamihaiken (V2.05J 2003/05/12 18:00) */
	DRIVER( zokuotena )	/* Zoku Otenamihaiken (V2.03J 2001/02/16 16:00) */
	DRIVER( zooo )	/* Zooo (V2.01JA 2004/04/13 12:00) */
	DRIVER( otenamhf )	/* Otenami Haiken Final (V2.07JC 2005/04/20 15:36) */
	DRIVER( mahjngoh )	/* Mahjong Oh (V2.06J 1999/11/23 08:52:22) */
	DRIVER( shanghss )	/* Shanghai Shoryu Sairin (V2.03J 2000/05/26 12:45:28) */
	DRIVER( soutenry )	/* Soutenryu (V2.07J 2000/12/14 11:13:02) */
	DRIVER( usagi )	/* Usagi (V2.02J 2001/10/02 12:41:19) */
	DRIVER( shangtou )	/* Shanghai Sangokuhai Tougi (Ver 2.01J 2002/01/18 18:26:58) */
	DRIVER( nightrai )	/* Night Raid (V2.03J 2001/02/26 17:00) */
	DRIVER( otenki )	/* Otenki Kororin (V2.01J 2001/07/02 10:00) */
	DRIVER( xiistag )	/* XII Stag (V2.01J 2002/6/26 22:27) */
	DRIVER( aerofgtsg )	/* Aero Fighters Special (VER 1.00G) */
	DRIVER( brvbladeg )	/* Brave Blade (VER 1.40G) */
	DRIVER( flamegung )	/* Flame Gunner (VER 1.40G) */
	DRIVER( ftimpactg )	/* Fighters' Impact (VER 2.10G) */
	DRIVER( gdariusg )	/* G-Darius (VER 2.70G) */
	DRIVER( raystormg )	/* Ray Storm (VER 2.60G) */
	DRIVER( shngmtkbg )	/* Shanghai Matekibuyuu (VER 1.20G) */
	DRIVER( tblkkuzug )	/* The Block Kuzushi (VER 1.10G) */

	/* Namco System 11 */
	DRIVER( tekken )	/* Tekken (World, TE2/VER.C) */
	DRIVER( tekkenb )	/* Tekken (World, TE2/VER.B) */
	DRIVER( tekkenac )	/* Tekken (Asia, TE4/VER.C) */
	DRIVER( tekkenjb )	/* Tekken (Japan, TE1/VER.B) */
	DRIVER( tekken2 )	/* Tekken 2 Ver.B (World, TES2/VER.D) */
	DRIVER( tekken2b )	/* Tekken 2 Ver.B (World, TES2/VER.B) */
	DRIVER( tekken2ub )	/* Tekken 2 Ver.B (US, TES3/VER.B) */
	DRIVER( tekken2a )	/* Tekken 2 (World, TES2/VER.A) */
	DRIVER( souledge )	/* Soul Edge Ver. II (Asia, SO4/VER.C) */
	DRIVER( souledgeuc )	/* Soul Edge Ver. II (US, SO3/VER.C) */
	DRIVER( souledgeua )	/* Soul Edge (US, SO3/VER.A) */
	DRIVER( souledgeja )	/* Soul Edge (Japan, SO1/VER.A) */
	DRIVER( dunkmnia )	/* Dunk Mania (World, DM2/VER.C) */
	DRIVER( dunkmniajc )	/* Dunk Mania (Japan, DM1/VER.C) */
	DRIVER( xevi3dg )	/* Xevious 3D/G (World, XV32/VER.B) */
	DRIVER( xevi3dgj )	/* Xevious 3D/G (Japan, XV31/VER.A) */
	DRIVER( primglex )	/* Prime Goal EX (Japan, PG1/VER.A) */
	DRIVER( danceyes )	/* Dancing Eyes (World, DC2/VER.B) */
	DRIVER( danceyesj )	/* Dancing Eyes (Japan, DC1/VER.A) */
	DRIVER( pocketrc )
	DRIVER( starswep )	/* Star Sweep (World, STP2/VER.A) */
	DRIVER( starswepj )	/* Star Sweep (Japan, STP1/VER.A) */
	DRIVER( myangel3 )	/* Kosodate Quiz My Angel 3 (Japan, KQT1/VER.A) */
	DRIVER( ptblank2ua )	/* Point Blank 2 (US, GNB3/VER.A) */

	/* Namco System 12 */
	DRIVER( tekken3 )	/* Tekken 3 (TET1/VER.E1) */
	DRIVER( tekken3je1 )	/* Tekken 3 (TET1/VER.E1) */
	DRIVER( tekken3a )	/* Tekken 3 (TET2/VER.B) */
	DRIVER( tekken3b )	/* Tekken 3 (TET2/VER.A) */
	DRIVER( lbgrande )	/* Libero Grande (LG2/VER.A) */
	DRIVER( toukon3 )
	DRIVER( soulclbr )	/* Soul Calibur (SOC14/VER.C) */
	DRIVER( soulclbrac )	/* Soul Calibur (SOC14/VER.C) */
	DRIVER( soulclbrjc )	/* Soul Calibur (SOC11/VER.C) */
	DRIVER( soulclbrjb )	/* Soul Calibur (SOC11/VER.B) */
	DRIVER( soulclbrja2 )	/* Soul Calibur (SOC11/VER.A2) */
	DRIVER( ehrgeiz )	/* Ehrgeiz (EG3/VER.A) */
	DRIVER( ehrgeizua )	/* Ehrgeiz (EG3/VER.A) */
	DRIVER( sws98 )
	DRIVER( aplarail )
	DRIVER( mdhorse )	/* Derby Quiz My Dream Horse (MDH1/VER.A2) */
	DRIVER( technodr )
	DRIVER( tenkomor )	/* Tenkomori Shooting (TKM2/VER.A1) */
	DRIVER( tenkomorja1 )	/* Tenkomori Shooting (TKM1/VER.A1) */
	DRIVER( fgtlayer )	/* Fighting Layer (FTL0/VER.A) */
	DRIVER( fgtlayerja )	/* Fighting Layer (FTL0/VER.A) */
	DRIVER( pacapp )	/* Paca Paca Passion (PPP1/VER.A2) */
	DRIVER( ptblank2 )	/* Point Blank 2 (GNB5/VER.A) */
	DRIVER( sws99 )		/* Super World Stadium '99 (SS91/VER.A3) */
	DRIVER( tektagt )	/* Tekken Tag Tournament (TEG3/VER.C1) */
	DRIVER( tektagtuc1 )	/* Tekken Tag Tournament (TEG3/VER.C1) */
	DRIVER( tektagtub )	/* Tekken Tag Tournament (TEG3/VER.B) */
	DRIVER( tektagtjb )	/* Tekken Tag Tournament (TEG1/VER.B) */
	DRIVER( tektagtja3 )	/* Tekken Tag Tournament (TEG1/VER.A) */
	DRIVER( ghlpanic )	/* Ghoul Panic (OB2/VER.A) */
	DRIVER( pacapp2 )	/* Paca Paca Passion 2 (PKS1/VER.A) */
	DRIVER( mrdrillr )	/* Mr. Driller (US, DRI3/VER.A2) */
	DRIVER( mrdrillrja2 )	/* Mr. Driller (Japan, DRI1/VER.A2) */
	DRIVER( aquarush )	/* Aqua Rush (AQ1/VER.A1) */
	DRIVER( pacappsp )	/* Paca Paca Passion Special (PSP1/VER.A) */
	DRIVER( golgo13 )	/* Golgo 13 (GLG1/VER.A) */
	DRIVER( truckk )
	DRIVER( g13knd )	/* Golgo 13 Kiseki no Dandou (GLS1/VER.A) */

	/* Namco System 10 */
	DRIVER( mrdrilr2 )	/* Mr. Driller 2 (DR22 Ver.A) */
	DRIVER( mrdrilr2j )
	DRIVER( mrdrilr2u )
	DRIVER( gjspace )	/* Gekitoride-Jong Space (10011 Ver.A) */
	DRIVER( knpuzzle )	/* Kotoba no Puzzle Mojipittan (KPM1 Ver.A) */
	DRIVER( mrdrilrg )	/* Mr. Driller G (DRG1 Ver.A) */
	DRIVER( chocovdr )
	DRIVER( gamshara )	/* Gamshara (10021 Ver.A) */
	DRIVER( gamsharao )
	DRIVER( panikuru )
	DRIVER( startrgn )	/* Star Trigon (STT1 Ver.A) */
	DRIVER( konotako )
	DRIVER( ptblank3 )
	DRIVER( gunbalina )
	DRIVER( g13jnr )

	/* Konami GQ */
	DRIVER( cryptklr )	/* Crypt Killer (GQ420 UAA) */

	/* Konami GSAN1 */
	DRIVER( ddrkids )
	DRIVER( musclhit )
	DRIVER( runpuppy )

	/* Konami GV */
	DRIVER( konamigv )
	DRIVER( powyak96 )	/* GV017, Japan 1.03 */
	DRIVER( hyperath )	/* GV021, Japan 1.00 */
	DRIVER( lacrazyc )	/* GV027, Asia 1.10 */
	DRIVER( susume )	/* GV027, Japan 1.20 */
	DRIVER( btchamp )	/* GV053, UAA01 */
	DRIVER( kdeadeye )	/* GV054, UAA01 */
	DRIVER( weddingr )	/* GX624, JAA */
	DRIVER( nagano98 )	/* GX720, EAA */
	DRIVER( simpbowl )	/* GQ829, UAA */

	/* Konami System 573 */
	DRIVER( sys573 )
	DRIVER( strgchmp )
	DRIVER( hndlchmp )
	DRIVER( hndlchmpj )
	DRIVER( darkhleg )
	DRIVER( fbaitbc )
	DRIVER( bassangl )
	DRIVER( powyakex )
	DRIVER( jppyex98 )
	DRIVER( konam80s )
	DRIVER( konam80u )
	DRIVER( konam80j )
	DRIVER( konam80a )
	DRIVER( konam80k )
	DRIVER( fbait2bc )
	DRIVER( bassang2 )
	DRIVER( fbaitmc )
	DRIVER( fbaitmcu )
	DRIVER( fbaitmcj )
	DRIVER( fbaitmca )
	DRIVER( cr589fw )
	DRIVER( cr589fwa )
	DRIVER( kicknkick )

	/* Mitchell games */
	DRIVER( mgakuen )	/* (c) 1988 Yuga */
	DRIVER( 7toitsu )	/* (c) 1988 Yuga */
	DRIVER( mgakuen2 )	/* (c) 1989 Face */
	DRIVER( pkladies )	/* (c) 1989 Mitchell */
	DRIVER( pkladiesl )	/* (c) 1989 Leprechaun */
	DRIVER( pkladiesla )	/* (c) 1989 Leprechaun */
	DRIVER( dokaben )	/*  3/1989 (c) 1989 Capcom (Japan) */
	DRIVER( dokaben2 )
				/* 8/1989 Dokaben 2 (baseball) */
	DRIVER( pang )		/* (c) 1989 Mitchell (World) */
	DRIVER( pangb )		/* bootleg */
	DRIVER( bbros )		/* (c) 1989 Capcom (US) not listed on Capcom's site */
	DRIVER( pompingw )	/* (c) 1989 Mitchell (Japan) */
	DRIVER( cbasebal )	/* 10/1989 (c) 1989 Capcom (Japan) (different hardware) */
	DRIVER( cworld )	/* 11/1989 (QUIZ 1) (c) 1989 Capcom */
	DRIVER( hatena )	/* 28/02/1990 (QUIZ 2) (c) 1990 Capcom (Japan) */
	DRIVER( spang )		/* 14/09/1990 (c) 1990 Mitchell (World) */
	DRIVER( spangj )	/* --/--/1990 (c) 1990 Mitchell (Japan) */
	DRIVER( sbbros )	/* 01/10/1990 (c) 1990 Mitchell + Capcom (US) not listed on Capcom's site */
	DRIVER( marukin )	/* 17/10/1990 (c) 1990 Yuga (Japan) */
	DRIVER( marukina )	/* 17/10/1990 (c) 1990 Yuga (Japan) */
	DRIVER( qtono1 )	/* 25/12/1990 (QUIZ 3) (c) 1991 Capcom (Japan) */
				/* 4/1991 Ashita Tenki ni Naare (golf) */
	DRIVER( qsangoku )	/* 07/06/1991 (QUIZ 4) (c) 1991 Capcom (Japan) */
	DRIVER( block )		/* 10/09/1991 (c) 1991 Capcom (World) */
	DRIVER( blockr2 )	/* 10/09/1991 (c) 1991 Capcom (World) */
	DRIVER( blockj )	/* 10/09/1991 (c) 1991 Capcom (Japan) */
	DRIVER( blockr1 )	/* 06/11/1991 (c) 1991 Capcom (World) (Joystick version, bad dump?) */
	DRIVER( blockbl )	/* bootleg */

	/* Incredible Technologies games */
	/* http://www.itsgames.com */
	DRIVER( capbowl )	/* (c) 1988 Incredible Technologies */
	DRIVER( capbowl2 )	/* (c) 1988 Incredible Technologies */
	DRIVER( capbowl3 )	/* (c) 1988 Incredible Technologies */
	DRIVER( capbowl4 )	/* (c) 1989 Incredible Technologies */
	DRIVER( clbowl )	/* (c) 1989 Incredible Technologies */
	DRIVER( bowlrama )	/* (c) 1991 P & P Marketing */
	DRIVER( wfortune )	/* (c) 1989 GameTek */
	DRIVER( wfortunea )	/* (c) 1989 GameTek */
	DRIVER( grmatch )
	DRIVER( stratab )	/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( stratab1 )	/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( sstrike )	/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( gtg )		/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( gtgj31 )	/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( gtgt10 )		/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( hstennis )	/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( hstennis10 )	/* (c) 1990 Strata/Incredible Technologies */
	DRIVER( slikshot )	/* (c) 1990 Grand Products/Incredible Technologies */
	DRIVER( slikshot17 )	/* (c) 1990 Grand Products/Incredible Technologies */
	DRIVER( slikshot16 )	/* (c) 1990 Grand Products/Incredible Technologies */
	DRIVER( dynobop )	/* (c) 1990 Grand Products/Incredible Technologies */
	DRIVER( arlingtn )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( arlingtna )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( peggle )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( pegglet )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( pokrdice )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( rimrockn )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( rimrockn20 )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( rimrockn16 )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( rimrockn12 )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( ninclown )	/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( gpgolf )	/* (c) 1992 Strata/Incredible Technologies */
	DRIVER( gtg2 )		/* (c) 1992 Strata/Incredible Technologies */
	DRIVER( gtg2t )		/* (c) 1989 Strata/Incredible Technologies */
	DRIVER( gtg2j )		/* (c) 1991 Strata/Incredible Technologies */
	DRIVER( neckneck )	/* (c) 1992 Bundra Games/Incredible Technologies */
	DRIVER( timekill )	/* (c) 1992 Strata/Incredible Technologies */
	DRIVER( timekill131 )	/* (c) 1992 Strata/Incredible Technologies */
	DRIVER( hardyard )	/* (c) 1993 Strata/Incredible Technologies */
	DRIVER( hardyard10 )	/* (c) 1993 Strata/Incredible Technologies */
	DRIVER( bloodstm )	/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( bloodstm220 )	/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( bloodstm210 )	/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( bloodstm110 )	/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( pairs )		/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( pairsred )
	DRIVER( pairsa )	/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( hotmemry )	/* (c) 1994 Tuning/Incredible Technologies */
	DRIVER( drivedge )	/* (c) 1994 Strata/Incredible Technologies */
	DRIVER( wcbowl )	/* (c) 1995 Incredible Technologies */
	DRIVER( wcbowl165 )	/* (c) 1995 Incredible Technologies */
	DRIVER( wcbowl161 )	/* (c) 1995 Incredible Technologies */
	DRIVER( wcbowl140 )	/* (c) 1995 Incredible Technologies */
	DRIVER( wcbowl12 )	/* (c) 1995 Incredible Technologies */
	DRIVER( sftm )		/* (c) 1995 Capcom/Incredible Technologies */
	DRIVER( sftm110 )	/* (c) 1995 Capcom/Incredible Technologies */
	DRIVER( sftm111 )	/* (c) 1995 Capcom/Incredible Technologies */
	DRIVER( sftmj112 )		/* (c) 1995 Capcom/Incredible Technologies */
	DRIVER( shufshot )	/* (c) Strata/Incredible Technologies */
	DRIVER( shufshot139 )	/* (c) Strata/Incredible Technologies */
	DRIVER( shufshot137 )	/* (c) Strata/Incredible Technologies */
	DRIVER( wcbowldx )	/* (c) 1999 Incredible Technologies */
	DRIVER( wcbowldx200 )	/* (c) 1999 Incredible Technologies */

	DRIVER( gt3d )		/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dl192 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dl191 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3ds192 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dv18 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dv17 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dv16 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dv15 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dv14 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dt231 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt3dt211 )	/* (c) 1995 Incredible Technologies */
	DRIVER( gt97 )		/* (c) 1997 Incredible Technologies */
	DRIVER( gt97v122 )	/* (c) 1997 Incredible Technologies */
	DRIVER( gt97v121 )	/* (c) 1997 Incredible Technologies */
	DRIVER( gt97s121 )	/* (c) 1997 Incredible Technologies */
	DRIVER( gt97v120 )	/* (c) 1997 Incredible Technologies */
	DRIVER( gt97t240 )	/* (c) 1997 Incredible Technologies */
	DRIVER( gt98 )		/* (c) 1998 Incredible Technologies */
	DRIVER( gt98v100 )	/* (c) 1998 Incredible Technologies */
	DRIVER( gt98s100 )	/* (c) 1998 Incredible Technologies */
	DRIVER( gt98t303 )	/* (c) 1998 Incredible Technologies */
	DRIVER( gt99 )		/* (c) 1999 Incredible Technologies */
	DRIVER( gt99s100 )	/* (c) 1999 Incredible Technologies */
	DRIVER( gt99t400 )	/* (c) 1999 Incredible Technologies */
	DRIVER( gtroyal )	/* (c) 1999 Incredible Technologies */
	DRIVER( gt2k )		/* (c) 2000 Incredible Technologies */
	DRIVER( gt2ks100 )	/* (c) 2000 Incredible Technologies */
	DRIVER( gt2kt500 )	/* (c) 2000 Incredible Technologies */
	DRIVER( gtsupreme )	/* (c) 2000 Incredible Technologies */
	DRIVER( shoottv )
	DRIVER( pubball )
	DRIVER( gtclassc )	/* (c) 2001 Incredible Technologies */
	DRIVER( gtclasscp )	/* (c) 2001 Incredible Technologies */
	DRIVER( gtclasscs )	/* (c) 2001 Incredible Technologies */

	/* Incredible Technologies Eagle */
	DRIVER( iteagle )
	DRIVER( virtpool )
	DRIVER( carnking )
	DRIVER( gtfore01 )
	DRIVER( gtfore02 )
	DRIVER( gtfore03 )
	DRIVER( gtfore03a )
	DRIVER( gtfore04 )
	DRIVER( gtfore04a )
	DRIVER( gtfore05 )
	DRIVER( gtfore05a )
	DRIVER( gtfore05b )
	DRIVER( gtfore05c )
	DRIVER( gtfore06 )
	DRIVER( bbh )
	DRIVER( bbhsc )
	DRIVER( bbhsca )
	DRIVER( bbh2sp )
	DRIVER( bbh2spa )
	DRIVER( bbh2spb )
	DRIVER( bbhcotw )

	/* Leland games */
	DRIVER( cerberus )	/* (c) 1985 Cinematronics */
	DRIVER( mayhem )	/* (c) 1985 Cinematronics */
	DRIVER( powrplay )	/* (c) 1985 Cinematronics */
	DRIVER( wseries )	/* (c) 1985 Cinematronics */
	DRIVER( alleymas )	/* (c) 1986 Cinematronics */
	DRIVER( upyoural )	/* (c) 1987 Cinematronics */
	DRIVER( dangerz )	/* (c) 1986 Cinematronics USA */
	DRIVER( basebal2 )	/* (c) 1987 Cinematronics */
	DRIVER( dblplay )	/* (c) 1987 Tradewest / Leland */
	DRIVER( strkzone )	/* (c) 1988 Leland */
	DRIVER( redlin2p )	/* (c) 1987 Cinematronics + Tradewest license */
	DRIVER( quarterb )	/* (c) 1987 Leland */
	DRIVER( quarterba )	/* (c) 1987 Leland */
	DRIVER( viper )		/* (c) 1988 Leland */
	DRIVER( teamqb )	/* (c) 1988 Leland */
	DRIVER( teamqb2 )	/* (c) 1988 Leland */
	DRIVER( aafb )		/* (c) 1989 Leland */
	DRIVER( aafbd2p )	/* (c) 1989 Leland */
	DRIVER( aafbc )		/* (c) 1989 Leland */
	DRIVER( aafbb )		/* (c) 1989 Leland */
	DRIVER( offroad )	/* (c) 1989 Leland */
	DRIVER( offroadt )	/* (c) 1989 Leland */
	DRIVER( pigout )	/* (c) 1990 Leland */
	DRIVER( pigouta )	/* (c) 1990 Leland */
	DRIVER( ataxx )		/* (c) 1990 Leland */
	DRIVER( ataxxa )	/* (c) 1990 Leland */
	DRIVER( ataxxj )	/* (c) 1990 Leland */
	DRIVER( wsf )		/* (c) 1990 Leland */
	DRIVER( wsf3 )		/* (c) 1990 Leland */
	DRIVER( indyheat )	/* (c) 1991 Leland */
	DRIVER( brutforc )	/* (c) 1991 Leland */
	DRIVER( asylum )	/* (c) 1991 Leland */

	/* Gremlin 8080 games */
	/* the numbers listed are the range of ROM part numbers */
	DRIVER( blockade )	/* 1-4 [1976 Gremlin] */
	DRIVER( comotion )	/* 5-7 [1976 Gremlin] */
	DRIVER( comotionp )	/* [1976 Gremlin] */
	DRIVER( hustle )	/* 16-21 [1977 Gremlin] */
	DRIVER( blasto )	/* [1978 Gremlin] */
	DRIVER( mineswpr )	/* [1977 Amutech] */
	DRIVER( mineswpr4 )	/* [1977 Amutech] */

	/* Gremlin/Sega "VIC dual game board" games */
	/* the numbers listed are the range of ROM part numbers */
	DRIVER( depthch )	/* 50-55 [1977 Gremlin?] */
	DRIVER( depthcho )	/*   ?   [1977 Gremlin?] */
	DRIVER( subhunt )	/*   ?   [1977 Taito] */
	DRIVER( safari )	/* 57-66 [1977 Gremlin?] */
	DRIVER( frogs )		/* 112-119 [1978 Gremlin?] */
	DRIVER( sspaceat )	/* 155-162 (c) */
	DRIVER( sspaceat2 )
	DRIVER( sspaceat3 )
	DRIVER( sspaceatc )	/* 139-146 (c) */
	DRIVER( sspacaho )	/* ? epr00001.bin - epr00008.bin */
	DRIVER( headon )	/* 163-167/192-193 (c) Gremlin */
	DRIVER( headon1 )	/* 163-167/192-193 (c) Gremlin */
	DRIVER( headon2 )	/* ???-??? (c) 1979 Sega */
				/* ???-??? Fortress */
				/* ???-??? Gee Bee */
				/* 255-270  Head On 2 / Deep Scan */
	DRIVER( invho2 )	/* 271-286 (c) 1979 Sega */
	DRIVER( nsub )		/* 268-275 (c) 1980 Sega */
	DRIVER( samurai )	/* 289-302 + upgrades (c) 1980 Sega */
	DRIVER( samuraij )	/* 289-302 + upgrades (c) 1980 Sega */
	DRIVER( invinco )	/* 310-318 (c) 1979 Sega */
	DRIVER( invds )		/* 367-382 (c) 1979 Sega */
	DRIVER( tranqgun )	/* 413-428 (c) 1980 Sega */
	DRIVER( nostromo )
				/* 450-465  Tranquilizer Gun (different version?) */
				/* ???-??? Car Hunt / Deep Scan */
	DRIVER( spacetrk )	/* 630-645 (c) 1980 Sega */
	DRIVER( spacetrkc )	/* (c) 1980 Sega */
	DRIVER( carnival )	/* 651-666 (c) 1980 Sega */
	DRIVER( carnivalc )	/* 501-516 (c) 1980 Sega */
	DRIVER( brdrline )	/* (c) 1980 Sega */
	DRIVER( brdrlinb )	/* bootleg */
	DRIVER( digger )	/* 684-691 no copyright notice */
	DRIVER( pulsar )	/* 790-805 (c) 1981 Sega */
	DRIVER( heiankyo )	/* (c) [1979?] Denki Onkyo */
	DRIVER( alphaho )	/* Data East */

	/* Sega G-80 vector games */
	DRIVER( spacfury )	/* (c) 1981 */
	DRIVER( spacfurya )	/* no copyright notice */
	DRIVER( zektor )	/* (c) 1982 */
	DRIVER( tacscan )	/* (c) 1982 */
	DRIVER( elim2 )		/* (c) 1981 Gremlin */
	DRIVER( elim2a )	/* (c) 1981 Gremlin */
	DRIVER( elim2c )	/* (c) 1981 Gremlin */
	DRIVER( elim4 )		/* (c) 1981 Gremlin */
	DRIVER( elim4p )	/* (c) 1981 Gremlin */
	DRIVER( startrek )	/* (c) 1982 */

	/* Sega G-80 raster games */
	DRIVER( astrob )	/* (c) 1981 */
	DRIVER( astrob2 )	/* (c) 1981 */
	DRIVER( astrob2a )	/* (c) 1981 */
	DRIVER( astrob1 )	/* (c) 1981 */
	DRIVER( 005 )		/* (c) 1981 */
	DRIVER( monsterb )	/* (c) 1982 */
	DRIVER( monsterb2 )	/* (c) 1982 */
	DRIVER( spaceod )	/* (c) 1981 */
	DRIVER( spaceod2 )	/* (c) 1981 */
	DRIVER( pignewt )	/* (c) 1983 */
	DRIVER( pignewta )	/* (c) 1983 */
	DRIVER( sindbadm )	/* 834-5244 (c) 1983 Sega */

	/* Sega "Zaxxon hardware" games */
	DRIVER( zaxxon )	/* (c) 1982 */
	DRIVER( zaxxon2 )	/* (c) 1982 */
	DRIVER( zaxxonb )	/* bootleg */
	DRIVER( szaxxon )	/* (c) 1982 */
	DRIVER( futspy )	/* (c) 1984 */
	DRIVER( razmataz )	/* modified 834-0213, 834-0214 (c) 1983 */
	DRIVER( ixion )		/* (c) 1983 */
	DRIVER( congo )		/* 605-5167 (c) 1983 */
	DRIVER( tiptop )	/* 605-5167 (c) 1983 */

	/* Sega SG1000 based games */
	DRIVER( chboxing )	/* (c) 1984 */
	DRIVER( chwrestl )	/* (c) 1985 */
        DRIVER( dokidoki )	/* (c) 1985 */

	/* Sega System 1 / System 2 games */
	DRIVER( starjack )	/* 834-5191 (c) 1983 (S1) */
	DRIVER( starjacks )	/* (c) 1983 Stern (S1) */
	DRIVER( regulus )	/* 834-5328?(c) 1983 (S1) */
	DRIVER( reguluso )	/* 834-5328?(c) 1983 (S1) */
	DRIVER( regulusu )	/* 834-5328?(c) 1983 (S1) */
	DRIVER( upndown )	/* (c) 1983 (S1) */
	DRIVER( upndownu )	/* (c) 1983 (S1) */
	DRIVER( mrviking )	/* 834-5383 (c) 1984 (S1) */
	DRIVER( mrvikingj )	/* 834-5383 (c) 1984 (S1) */
	DRIVER( swat )		/* 834-5388 (c) 1984 Coreland / Sega (S1) */
	DRIVER( flicky )	/* (c) 1984 (S1) */
	DRIVER( flickyo )	/* (c) 1984 (S1) */
	DRIVER( wmatch )	/* (c) 1984 (S1) */
	DRIVER( bullfgt )	/* 834-5478 (c) 1984 Sega / Coreland (S1) */
	DRIVER( thetogyu )	/* 834-5478 (c) 1984 Sega / Coreland (S1) */
	DRIVER( spatter )	/* 834-5583 (c) 1984 (S1) */
	DRIVER( ssanchan )	/* 834-5583 (c) 1984 (S1) */
	DRIVER( pitfall2 )	/* 834-5627 [1985?] reprogrammed, (c) 1984 Activision (S1) */
	DRIVER( pitfall2u )	/* 834-5627 [1985?] reprogrammed, (c) 1984 Activision (S1) */
	DRIVER( seganinj )	/* 834-5677 (c) 1985 (S1) */
	DRIVER( seganinju )	/* 834-5677 (c) 1985 (S1) */
	DRIVER( ninja )		/* 834-5677 (c) 1985 (S1) */
	DRIVER( nprinces )	/* 834-5677 (c) 1985 (S1) */
	DRIVER( nprinceso )	/* 834-5677 (c) 1985 (S1) */
	DRIVER( nprincesu )	/* 834-5677 (c) 1985 (S1) */
	DRIVER( nprincesb )	/* bootleg? (S1) */
	DRIVER( imsorry )	/* 834-5707 (c) 1985 Coreland / Sega (S1) */
	DRIVER( imsorryj )	/* 834-5707 (c) 1985 Coreland / Sega (S1) */
	DRIVER( teddybb )	/* 834-5712 (c) 1985 (S1) */
	DRIVER( teddybbo )	/* 834-5712 (c) 1985 (S1) */
	DRIVER( hvymetal )	/* 834-5745 (c) 1985 (S2?) */
	DRIVER( myhero )	/* 834-5755 (c) 1985 (S1) */
	DRIVER( sscandal )	/* 834-5755 (c) 1985 Coreland / Sega (S1) */
	DRIVER( myherok )	/* 834-5755 (c) 1985 Coreland / Sega (S1) */
	DRIVER( shtngmst )	/* 834-5719/5720 (c) 1985 (S2) */
	DRIVER( choplift )	/* 834-5795 (c) 1985, (c) 1982 Dan Gorlin (S2) */
	DRIVER( chopliftu )	/* 834-5795 (c) 1985, (c) 1982 Dan Gorlin (S2) */
	DRIVER( chopliftbl )	/* bootleg (S2) */
	DRIVER( 4dwarrio )	/* 834-5918 (c) 1985 Coreland / Sega (S1) */
	DRIVER( brain )		/* (c) 1986 Coreland / Sega (S2?) */
	DRIVER( raflesia )	/* 834-5753 (c) 1985 Coreland / Sega (S1) */
	DRIVER( wboy )		/* 834-5984 (c) 1986 + Escape license (S1) */
	DRIVER( wboyo )		/* 834-5984 (c) 1986 + Escape license (S1) */
	DRIVER( wboy2 )		/* 834-5984 (c) 1986 + Escape license (S1) */
	DRIVER( wboy2u )	/* 834-5984 (c) 1986 + Escape license (S1) */
	DRIVER( wboy3 )		/* 834-5984 (c) 1986 + Escape license (S1) */
	DRIVER( wboyu )		/* 834-5753 (? maybe a conversion) (c) 1986 + Escape license (S1) */
	DRIVER( wbdeluxe )	/* (c) 1986 + Escape license (S1) */
	DRIVER( wboysys2 )      /* 834-5984  (c) 1986 + Escape license (S1) */
	DRIVER( gardia )	/* 834-6119 (S2?) */
	DRIVER( gardiab )	/* bootleg */
	DRIVER( nob )		/* (c) 1986 Coreland / Data East */
	DRIVER( nobb )	/* bootleg */
	DRIVER( blockgal )	/* 834-6303 (S1) */
	DRIVER( blockgalb )	/* bootleg */
	DRIVER( tokisens )	/* (c) 1987 (S2) */
	DRIVER( tokisensa )	/* (c) 1987 (from a bootleg board) (S2) */
	DRIVER( wbml )		/* bootleg (S2) */
	DRIVER( wbmljo )	/* (c) 1987 Sega/Westone (S2) */
	DRIVER( wbmljb )	/* (c) 1987 Sega/Westone (S2) */
	DRIVER( wbmlb )		/* bootleg? (S2) */
    DRIVER( wbmlvc )    /* (c) 2009 Sega/Westone (S2) Virtual Console English Version */
	DRIVER( dakkochn )	/* 836-6483? (S2) */
	DRIVER( ufosensi )	/* 834-6659 (S2) */
	DRIVER( ufosensib )	/* bootleg */
/*
 * other System 1 / System 2 games:
 *
 * WarBall
 * Sanrin Sanchan
 * DokiDoki Penguin Land *not confirmed
 */

	/* Sega System E games (Master System hardware) */
	DRIVER( hangonjr )	/* (c) 1985 */
	DRIVER( transfrm )	/* 834-5803 (c) 1986 */
	DRIVER( astrofl )	/* 834-5803 (c) 1986 */
	DRIVER( ridleofp )	/* (c) 1986 Sega / Nasco */
	DRIVER( slapshtr )      /* (c) 1986 */
	DRIVER( opaopa )        /* (c) 1987 */
        DRIVER( opaopan )       /* (c) 1987 */
	DRIVER( megrescu )	/* (c) 1987 Sega / Exa */
	DRIVER( fantzn2 )	/* (c) 1988 */
	DRIVER( tetrisse )	/* (c) 1988 */

	/* other Sega 8-bit games */
	DRIVER( turbo )		/* (c) 1981 Sega */
	DRIVER( turboa )	/* (c) 1981 Sega */
	DRIVER( turbob )	/* (c) 1981 Sega */
	DRIVER( turboc )	/* (c) 1981 Sega */
	DRIVER( turbod )	/* (c) 1981 Sega */
	DRIVER( turboe )	/* (c) 1981 Sega */
	DRIVER( turbobl )	/* bootleg */
	DRIVER( subroc3d )	/* (c) 1982 Sega */
	DRIVER( buckrog )	/* (c) 1982 Sega */
	DRIVER( buckrogn )	/* (c) 1982 Sega */
	DRIVER( buckrogn2 )	/* (c) 1982 Sega */
	DRIVER( zoom909 )	/* (c) 1982 Sega */
	DRIVER( kopunch )	/* 834-0103 (c) 1981 Sega */
	DRIVER( suprloco )	/* (c) 1982 Sega */
	DRIVER( suprlocoo )	/* (c) 1982 Sega */
	DRIVER( dotrikun )	/* cabinet test board */
	DRIVER( dotrikun2 )	/* cabinet test board */
	DRIVER( spcpostn )	/* (c) 1986 Sega / Nasco" */
	DRIVER( angelkds )	/* 833-6599 (c) 1988 Sega / Nasco? */
	DRIVER( calorie )	/* (c) 1986 Sega */
	DRIVER( calorieb )	/* (c) 1986 Sega (but bootleg) */

	/* Enduro Racer / Space Harrier / Hang On */
	DRIVER( enduror )	/* (c) 1985 (FD1089B, decrypted) */
	DRIVER( enduror1 )	/* (c) 1985 (FD1089B, decrypted) */
	DRIVER( endurob2 )	/* (c) 1985 (Beta bootleg) */
	DRIVER( endurobl )	/* (c) 1985 (Herb bootleg) */
	DRIVER( hangon )	/* (c) 1985 */
	DRIVER( sharrier )	/* (c) 1985 */
	DRIVER( sharrier1 )	/* (c) 1985 */
	DRIVER( shangonrb )	/* (c) 1992 (but bootleg, hangon hw?) */

	/* Pre-16 */
	DRIVER( aliensynjo )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( aliensyn2 )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( bodyslam )	/* (c) 1986 (8751) */
	DRIVER( dumpmtmt )	/* (c) 1986 (Japan) */
	DRIVER( mjleague )	/* (c) 1985 */
	DRIVER( quartet )	/* (c) 1986 (8751) */
	DRIVER( quarteta )	/* (c) 1986 (8751) */
	DRIVER( quartet2 )	/* (c) 1986 (8751) */
	DRIVER( quartet2a )	/* (c) 1986 (8751) */

	/* System16A */
	DRIVER( afighter )	/* (c) 1986 (FD1089A, decrypted) */
	DRIVER( alexkidd )	/* (c) 1986 (FD1089A, decrypted) */
	DRIVER( alexkidd1 )	/* (c) 1986 */
	DRIVER( fantzone )	/* (c) 1986 */
	DRIVER( fantzone1 )	/* (c) 1986 */
	DRIVER( sdi )		/* (c) 1987 (FD1089B, decrypted) */
	DRIVER( shinobi )	/* (c) 1987 */
	DRIVER( shinobi1 )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( sjryuko1 )	/* (c) 1988 White Board (FD1089B, decrypted) */
	DRIVER( tetris )	/* (c) 1988 (FD1094, decrypted) S16A */
	DRIVER( tetris3 )	/* (c) 1988 (FD1094, decrypted) S16A */
	DRIVER( timescan1 )	/* (c) 1987 (FD1089B, decrypted) */
	DRIVER( wb31 )		/* (c) 1988 Sega / Westone (FD1094, decrypted) */

	/* System 16B */
	DRIVER( ultracin )
	DRIVER( lockonph )
	DRIVER( dfjail )
	DRIVER( isgsm )
	DRIVER( tetrbx )
	DRIVER( shinfz )
	DRIVER( aceattac )	/* (c) 1988 (protected) */
	DRIVER( aliensyn )	/* (c) 1987 */
	DRIVER( aliensyn3 )	/* (c) 1987 (FD1089A, decrypted) */
	DRIVER( altbeast )	/* (c) 1988 (8751) */
	DRIVER( altbeastj )	/* (c) 1988 (8751) */
	DRIVER( altbeast6 )	/* (c) 1988 (8751) */
	DRIVER( altbeast4 )	/* (c) 1988 (MC-8123B) */
	DRIVER( altbeastj3 )	/* (c) 1988 (FD1094, decrypted) */
	DRIVER( altbeast2 )	/* (c) 1988 (MC-8123B) */
	DRIVER( altbeastj1 )	/* (c) 1988 (protected) */
	DRIVER( aurail )	/* (c) 1990 Sega / Westone */
	DRIVER( aurail1 )	/* (c) 1990 Sega / Westone (FD1089B, decrypted) */
	DRIVER( aurailj )	/* (C) 1990 Sega / Westone (FD1089A, decrypted) */
	DRIVER( bayroute )	/* (c) 1989 Sunsoft / Sega (FD1094, decrypted) */
	DRIVER( bayroutej )	/* (c) 1989 Sunsoft / Sega (FD1094, decrypted) */
	DRIVER( bayroute1 )	/* (c) 1989 Sunsoft / Sega */
	DRIVER( bullet )	/* (c) 1987 (protected) */
	DRIVER( cotton )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( cottonu )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( cottonja )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( ddux )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( ddux1 )		/* (c) 1989 (8751) */
	DRIVER( dunkshot )	/* (c) 1987 (FD1089A, decrypted) */
	DRIVER( dunkshoto )	/* (c) 1986 (FD1089A, decrypted) */
	DRIVER( eswat )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( eswatu )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( eswatj )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( exctleag )	/* (protected) */
	DRIVER( fantzn2x )      /* (c) 2008 (Sega, M2) */
	DRIVER( fantzn2xp )     /* (c) 2008 (Sega, M2) */
	DRIVER( fpoint )	/* (c) 1989 (Japan, FD1094, decrypted) */
	DRIVER( fpoint1 )	/* (c) 1989 (Japan, FD1094, decrypted) */
	DRIVER( goldnaxe )	/* (c) 1989 (8751) */
	DRIVER( goldnaxeu )	/* (c) 1989 (protected) */
	DRIVER( goldnaxej )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( goldnaxe3 )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( goldnaxe2 )	/* (c) 1989 (8751) */
	DRIVER( goldnaxe1 )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( hwchamp )	/* (c) 1987 */
	DRIVER( mvp )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( mvpj )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( passsht )	/* (c) 1988 (FD1094, decrypted) */
	DRIVER( passshta )	/* (c) 1988 (FD1094, decrypted) */
	DRIVER( passshtj )	/* (c) 1988 (FD1094, decrypted) */
	DRIVER( riotcity )	/* (c) 1991 Sega / Westone */
	DRIVER( ryukyu )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( ryukyua )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( sdib )		/* (c) 1987 (FD1089A, decrypted) */
	DRIVER( sdibl )		/* (c) 1987 bootleg */
	DRIVER( defense )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( shinobi4 )	/* (c) 1987 */
	DRIVER( shinobi3 )	/* (c) 1987 */
	DRIVER( shinobi2 )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( sonicbom )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( sjryuko )	/* (c) 1988 White Board (FD1094, decrypted) */
	DRIVER( suprleag )	/* (c) 1987 (protected) */
	DRIVER( tetris2 )	/* (c) 1988 (FD1094, decrypted) S16B */
	DRIVER( tetris1 )	/* (c) 1988 (FD1094, decrypted) S16B */
	DRIVER( timescan )	/* (c) 1987 */
	DRIVER( toryumon )	/* (c) 1995 */
	DRIVER( tturf )		/* (c) 1989 Sega / Sunsoft (8751) */
	DRIVER( tturfu )	/* (c) 1989 Sega / Sunsoft (8751) */
	DRIVER( wb3 )		/* (c) 1988 Sega / Westone (8751) */
	DRIVER( wb34 )		/* (c) 1988 Sega / Westone (FD1094, decrypted) */
	DRIVER( wb33 )		/* (c) 1988 Sega / Westone (FD1094, decrypted) */
	DRIVER( wb32 )		/* (c) 1988 Sega / Westone (FD1094, decrypted) */
	DRIVER( wrestwar )	/* (c) 1989 (8751) */
	DRIVER( wrestwar2 )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( wrestwar1 )	/* (c) 1989 (FD1094, decrypted) */

	/* Philko Boards */
	DRIVER( atomicp )	/* (c) 1990 Philko - korean clone board */
	DRIVER( snapper )	/* (c) 1990 Philko - korean clone board */


	/* S16 Bootlegs */
	DRIVER( bayrouteb1 )	/* (c) 1989 (protected) (bootleg) */
	DRIVER( bayrouteb2 )	/* (c) 1989 (protected) (bootleg) */
	DRIVER( dduxbl )	/* (c) 1989 (Datsu bootleg) */
	DRIVER( eswatbl )	/* BOOTLEG */
	DRIVER( fpointbl )	/* (c) 1989 (Datsu bootleg) */
	DRIVER( fpointbj )	/* (c) 1989 (Datsu bootleg, Japan) */
	DRIVER( goldnaxeb1 )	/* BOOTLEG  */
	DRIVER( passht4b )	/* bootleg */
	DRIVER( passshtb )	/* bootleg */
	DRIVER( shinobls )	/* (c) 1987 (but bootleg) */
	DRIVER( tetrisbl )	/* (c) 1988 (but bootleg) */
	DRIVER( beautyb )	/* (c) 1991 AMT */
	DRIVER( iqpipe )	/* (c) 1991 AMT */
	DRIVER( tturfbl )	/* (c) 1989 (Datsu bootleg) */
	DRIVER( wb3bbl )	/* BOOTLEG */

	/* System 18 */
	DRIVER( aquario )       /* (c) 2021 Sega / Westone Unreleased Prototype */
	DRIVER( astorm )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( astorm3 )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( astormu )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( astormj )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( bloxeed )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( bloxeeda )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( shdancer )	/* (c) 1989 */
	DRIVER( shdancerj )	/* (c) 1989 */
	DRIVER( shdancer1 )	/* (c) 1989 */
	DRIVER( ddcrew )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( ddcrewu )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( ddcrew2 )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( ddcrew1 )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( ddcrewj )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( ddcrewj2 )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( cltchitr )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( cltchitrj )	/* (c) 1991 (FD1094, decrypted) */
	DRIVER( desertbr )	/* (c) 1993 (FD1094, decrypted) */
	DRIVER( desertbrj )	/* (c) 1993 (FD1094, decrypted) */
	DRIVER( hamaway )       /* (c) 1991 Sega / Santos Unreleased Prototype */
	DRIVER( mwalk )		/* (c) 1990 (FD1094+8751, decrypted) */
	DRIVER( mwalku )	/* (c) 1990 (FD1094+8751, decrypted) */
	DRIVER( mwalkj )	/* (c) 1990 (FD1094+8751, decrypted) */
	DRIVER( pontoon )
	DRIVER( lghost )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( lghostu )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( lghostj )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( wwallyj )	/* (c) 1992 (FD1094, decrypted) */
	DRIVER( wwallyja )	/* (c) 1992 (FD1094, decrypted) */
	DRIVER( wwallyja3p )	/* (c) 1992 (FD1094, decrypted) */

	/* System18 Bootlegs */
	DRIVER( astormbl )	/* BOOTLEG */
	DRIVER( shdancbl )	/* BOOTLEG */
	DRIVER( mwalkbl )	/* BOOTLEG */


	/* Outrun Hardware */
	DRIVER( outrun )	/* (c) 1986 (bootleg)*/
	DRIVER( outrunra )	/* (c) 1986 Sega */
	DRIVER( outrundxa )	/* (c) 1986 Sega */
	DRIVER( outrunb )	/* (c) 1986 (protected beta bootleg) */
	DRIVER( outruneh )	/* hack (Chris White) */
	DRIVER( outruneha )	/* hack (Chris White) */
	DRIVER( outrundxeh )	/* hack (Chris White) */
	DRIVER( outrundxeha )	/* hack (Chris White) */
	DRIVER( toutrun )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( toutrun3 )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( toutrun2 )	/* (c) 1987 (protected) */
	DRIVER( shangon )	/* (c) 1987 (protected) */
	DRIVER( shangon3 )	/* (c) 1987 (FD1089B, decrypted) */
	DRIVER( shangon2 )	/* (c) 1987 (FD1089B, decrypted) */
	DRIVER( shangon1 )	/* (c) 1987 (FD1089B, decrypted) */
	DRIVER( shangonle )	/* (c) 1991 */

	/* X Board */
	DRIVER( aburner )	/* (c) 1987 */
	DRIVER( aburner131 )	/* (c) 1987 */
	DRIVER( aburner2 )	/* (c) 1987 */
	DRIVER( aburner2g )	/* (c) 1987 */
	DRIVER( lastsurv )
	DRIVER( thndrbld )	/* (c) 1987 (FD1094, decrypted) */
	DRIVER( thndrbld1 )	/* (c) 1987 */
	DRIVER( loffire )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( loffireu )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( loffirej )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( rachero )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( abcop )		/* (c) 1990 (FD1094, decrypted) */
	DRIVER( abcopj )	/* (c) 1990 (FD1094, decrypted) */

	DRIVER( gprider )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( gpriders )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( gprideru )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( gpriderus )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( gpriderj )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( gpriderjs )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( smgp )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgp6 )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgp5 )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgpu )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgpu2 )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgpu1 )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgpj )		/* (c) 1989 (FD1094, decrypted) */
	DRIVER( smgpja )	/* (c) 1989 (FD1094, decrypted) */

	/* Y-Board */
	DRIVER( gforce2 )	/* (c) 1988 */
	DRIVER( gforce2sd )	/* (c) 1988 */
	DRIVER( gforce2ja )	/* (c) 1988 */
	DRIVER( gforce2j )	/* (c) 1988 */
	DRIVER( gloc )		/* (c) 1990 */
	DRIVER( glocj )		/* (c) 1990 */
	DRIVER( glocu )		/* (c) 1990 */
	DRIVER( glocr360 )	/* (c) 1990 */
	DRIVER( glocr360j )	/* (c) 1990 */
	DRIVER( strkfgtr )	/* (c) 1991 */
	DRIVER( strkfgtrj )	/* (c) 1991 */
	DRIVER( pdrift )	/* (c) 1988 */
	DRIVER( pdrifta )	/* (c) 1988 */
	DRIVER( pdrifte )	/* (c) 1988 */
	DRIVER( pdriftj )	/* (c) 1988 */
	DRIVER( pdriftjb )	/* (c) 1988 */
	DRIVER( pdriftja )	/* (c) 1988 */
	DRIVER( pdriftl )
	DRIVER( rchase )	/* (c) 1991 */
	DRIVER( rchasej )	/* (c) 1991 */
	DRIVER( rchasejb )	/* (c) 1991 */

/*
 * Sega System 24 game list
 * Apr.1988 Hot Rod
 * Oct.1988 Scramble Spirits
 * Nov.1988 Gain Ground
 * Apr.1989 Crack Down
 * Aug.1989 Jumbo Ozaki Super Masters
 * Jun.1990 Bonanza Bros.
 * Dec.1990 Rough Racer
 * Feb.1991 Quiz Syukudai wo Wasuremashita
 * Jul.1991 Dynamic C.C.
 * Dec.1991 Quiz Rouka ni Tattenasai
 * Dec.1992 Tokorosan no MahMahjan
 * May.1993 Quiz Mekurumeku Story
 * May.1994 Tokorosan no MahMahjan 2
 * Sep.1994 Quiz Ghost Hunter
 */
	/* disk based */
	DRIVER( hotrod )	/* (c) 1988 */
	DRIVER( hotroda )	/* (c) 1988 */
	DRIVER( hotrodj )	/* (c) 1988 */
	DRIVER( hotrodja )	/* (c) 1988 */
	DRIVER( sspirits ) 	/* (c) 1988 */
	DRIVER( sspiritj ) 	/* (c) 1988 */
	DRIVER( sspirtfc )	/* (c) 1988 (protected) */
	DRIVER( gground )	/* (c) 1988 (FD1094, decrypted) */
	DRIVER( ggroundj )	/* (c) 1988 (FD1094, decrypted) */
	DRIVER( crkdown )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( crkdownu )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( crkdownj )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( sgmast )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( sgmastc )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( sgmastj )	/* (c) 1989 (FD1094, decrypted) */
	DRIVER( roughrac )	/* (c) 1990 (FD1094, decrypted) */
	DRIVER( bnzabros )	/* (c) 1990 */
	DRIVER( bnzabrosj )	/* (c) 1990 */
	DRIVER( qsww )		/* (c) 1991 */
	DRIVER( dcclubfd )	/* (c) 1991 */

	/* ROM based */
	DRIVER( dcclub )	/* (c) 1991 */
	DRIVER( qrouka )	/* (c) 1991 */
	DRIVER( quizmeku )	/* (c) 1992 */
	DRIVER( mahmajn )	/* (c) 1992 */
	DRIVER( qgh )		/* (c) 1994 */
	DRIVER( mahmajn2 )	/* (c) 1994 */

	/* Sega System 32 games */
	DRIVER( holo )		/* (c) 1992 (US) */
	DRIVER( svf )		/* (c) 1994 */
	DRIVER( svs )		/* (c) 1994 */
	DRIVER( svfo )	/* (c) 1994 */
	DRIVER( jleague )	/* (c) 1994 (Japan) */
	DRIVER( jleagueo )	/* (c) 1994 (Japan) */
	DRIVER( brival )	/* (c) 1992 (World) */
	DRIVER( brivalj )	/* (c) 1992 (Japan) */
	DRIVER( radm )		/* (c) 1991 (World) */
	DRIVER( radmu )		/* (c) 1991 (US) */
	DRIVER( radr )		/* (c) 1991 (World) */
	DRIVER( radru )		/* (c) 1991 (US) */
	DRIVER( radrj )	/* (c) 1991 (Japan) */
	DRIVER( f1en )		/* (c) 1991 */
	DRIVER( f1enu )	/* (c) 1991 (US) */
	DRIVER( f1enj )	/* (c) 1991 (Japan) */
	DRIVER( alien3 )	/* (c) 1993 */
	DRIVER( alien3u )	/* (c) 1993 */
	DRIVER( alien3j )	/* (c) 1993 (Japan) */
	DRIVER( sonic )		/* (c) 1992 (Japan) */
	DRIVER( sonicp )	/* (c) 1992 (Japan) */
	DRIVER( jpark )		/* (c) 1994 */
	DRIVER( jparkj )	/* (c) 1993 (Japan, Rev A, Deluxe) */
	DRIVER( jparkja )	/* (c) 1993 (Japan, Deluxe) */
	DRIVER( jparkjc )	/* (c) 1993 (Japan, Rev A, Conversion) */
	DRIVER( ga2 )		/* (c) 1992 (World) */
	DRIVER( ga2u )		/* (c) 1992 (US) */
	DRIVER( ga2j )		/* (c) 1992 (Japan) */
	DRIVER( spidman )	/* (c) 1991 (World) */
	DRIVER( spidmanu )	/* (c) 1991 (US) */
	DRIVER( spidmanj )	/* (c) 1991 (Japan) */
	DRIVER( arabfgt )	/* (c) 1991 */
	DRIVER( arabfgtu )	/* (c) 1991 (US) */
	DRIVER( arabfgtj )	/* (c) 1991 (Japan) */
	DRIVER( arescue )	/* (c) 1992 */
	DRIVER( arescueu )	/* (c) 1992 (US) */
	DRIVER( arescuej )	/* (c) 1992 (Japan) */
	DRIVER( f1lap )		/* (c) 1993 */
	DRIVER( f1lapj )	/* (c) 1993 (Japan) */
	DRIVER( f1lapt )	/* (c) 1993 (World, unprotected) */
	DRIVER( dbzvrvs )	/* (c) 1994 Sega/Banpresto */
	DRIVER( darkedge )	/* (c) 1992 */
	DRIVER( darkedgej )	/* (c) 1992 (Japan) */
	DRIVER( slipstrm )	/* (c) 1995 Capcom */
	DRIVER( slipstrmh )	/* (c) 1995 Capcom (Hispanic) */

	/* Sega Multi System 32 games */
	DRIVER( orunners )	/* (c) 1992 (World) */
	DRIVER( orunnersu )	/* (c) 1992 (US) */
	DRIVER( orunnersj )	/* (c) 1992 (Japan) */
	DRIVER( harddunk )	/* (c) 1994 (World) */
	DRIVER( harddunkj )	/* (c) 1994 (Japan) */
	DRIVER( titlef )	/* (c) 1992 (World) */
	DRIVER( titlefu )	/* (c) 1992 (US) */
	DRIVER( titlefj )	/* (c) 1992 (Japan) */
	DRIVER( scross )	/* (c) 1992 (World) */
	DRIVER( scrossa )	/* (c) 1992 (World, linkable) */
	DRIVER( scrossu )	/* (c) 1992 (US) */

	/* Model 1 Games */
	DRIVER( vf )		/* (c) 1993 */
	DRIVER( vr )		/* (c) 1992 */
	DRIVER( vformula )	/* (c) 1993 */
	DRIVER( swa )		/* (c) 1994 */
	DRIVER( swaj )		/* (c) 1994 */
	DRIVER( wingwar )	/* (c) 1994 */
	DRIVER( wingwaru )	/* (c) 1994 */
	DRIVER( wingwarj )	/* (c) 1994 */
	DRIVER( wingwar360 )	/* (c) 1994 */
	DRIVER( netmerc )	/* (c) 1993 */

	/* Sega H1 games */
	DRIVER( coolridr )	/* (c) 1995 */

	/* Sega ST-V games */
	DRIVER( stvbios )
	DRIVER( astrass )	/* (c) 1998 Sunsoft */
	DRIVER( bakubaku )	/* (c) 1996 */
	DRIVER( colmns97 )	/* (c) 1996 */
	DRIVER( cotton2 )	/* (c) 1997 Success */
	DRIVER( cotton2e )	/* bootleg, English translation */
	DRIVER( cottonbm )	/* (c) 1998 Success */
	DRIVER( cottonbme )	/* bootleg, English translation */
	DRIVER( decathlt )	/* (c) 1995 */
	DRIVER( decathlto )	/* (c) 1995 */
	DRIVER( diehard )	/* (c) 1996 */
	DRIVER( dnmtdeka )	/* (c) 1996 */
	DRIVER( ejihon )	/* (c) 1995 */
	DRIVER( elandore )	/* (c) 1998 Sai-Mate */
	DRIVER( ffreveng )	/* (c) 1999 Capcom */
	DRIVER( fhboxers )	/* (c) 1995 */
	DRIVER( findlove )	/* (c) 1996 Daika / FCF */
	DRIVER( finlarch )	/* (c) 1995 */
	DRIVER( gaxeduel )	/* (c) 1994 */
	DRIVER( grdforce )	/* (c) 1998 Success */
	DRIVER( groovef )	/* (c) 1996 Atlus */
	DRIVER( hanagumi )	/* (c) 1998 */
	DRIVER( introdon )	/* (c) 1996 Sunsoft / Success */
	DRIVER( kiwames )	/* (c) 1995 Athena */
	DRIVER( maruchan )	/* (c) 1992 Sega / Toyosuisan */
	DRIVER( myfairld )	/* (c) 1998 Micronet */
	DRIVER( othellos )	/* (c) 1998 Success */
	DRIVER( pblbeach )	/* (c) 1995 T&E Soft */
	DRIVER( prikura )	/* (c) 1996 Atlus */
	DRIVER( puyosun )	/* (c) 1996 Compile */
	DRIVER( puyosune )	/* bootleg, English translation */
	DRIVER( rsgun )		/* (c) 1998 Treasure */
	DRIVER( sandr )	/* (c) 1995 */
	DRIVER( thunt )		/* (c) 1995 Sega (Deniam License) */
	DRIVER( sasissu )	/* (c) 1998 Sega */
	DRIVER( seabass )	/* (c) 1998 A wave Inc (Able License) */
	DRIVER( shanhigw )	/* (c) 1996 */
	DRIVER( shienryu )	/* (c) 1997 Warashi */
	DRIVER( smleague )	/* (c) 1995 */
	DRIVER( sokyugrt )	/* (c) 1996 Raizing / 8ing */
	DRIVER( sss )		/* (c) 1998 Capcom / Cave / Victor */
	DRIVER( suikoenb )	/* (c) 1995 Data East */
	DRIVER( twcup98 )	/* (c) 1998 Techmo */
	DRIVER( vfkids )	/* (c) 1995 */
	DRIVER( vfremix )	/* (c) 1996 */
	DRIVER( vmahjong )	/* (c) 1997 Micronet */
	DRIVER( winterht )	/* (c) 1997 */
	DRIVER( znpwfv )	/* (c) 1997 */

	DRIVER( danchih )	/* (c) 1999 Altron (Tecmo License) */
	DRIVER( mausuke )	/* (c) 1995 Data East */
	DRIVER( batmanfr )	/* (c) 1996 Acclaim */

	DRIVER( techbowl )
	DRIVER( wasafari )
	DRIVER( critcrsh )	/* (c) 1995 Sega */

	DRIVER( sfish2 )	/* (c) 1995 */
	DRIVER( sfish2j )	/* (c) 1995 */

	/* Sega Model 2 Games */
	DRIVER( vf2 )		/* 1994 */
	DRIVER( vf2b )		/* 1994 */
	DRIVER( vf2a )		/* 1994 */
	DRIVER( vf2o )		/* 1994 */
	DRIVER( vcop2 )		/* 1995 */
	DRIVER( motoraid )	/* 1997 */
	DRIVER( motoraiddx )	/* 1997 */
	DRIVER( skytargt )	/* 1995 */
	DRIVER( airwlkrs )	/* 1997 */
	DRIVER( manxtt )		/* 1995 */
	DRIVER( manxttc )		/* 1995 */
	DRIVER( manxttdx )	/* 1995 */
	DRIVER( hpyagu98 )	/* 1998 */
	DRIVER( srallyc )		/* 1995 */
	DRIVER( srallycb )	/* 1995 */
	DRIVER( srallycc )	/* 1995 */
	DRIVER( srallycdx )	/* 1995 */
	DRIVER( srallycdxa )	/* 1995 */
	DRIVER( model1io )	/* 1994 */
	DRIVER( model1io2 )	/* 1994 */
	DRIVER( vcop )		/* 1994 */
	DRIVER( desert )		/* 1994 */
	DRIVER( daytona )		/* 1994 */
	DRIVER( vstriker )	/* 1994 */
	DRIVER( gunblade )	/* 1995 */
	DRIVER( rchase2 )		/* 1994 */
	DRIVER( rchase2a )	/* 1994 */
	DRIVER( doa )		/* 1996 */
	DRIVER( zerogun )		/* 1997 */
	DRIVER( pltkids )		/* 1998 */
	DRIVER( doaa )		/* 1996 */
	DRIVER( zeroguna )	/* 1997 */
	DRIVER( pltkidsa )	/* 1998 */
	DRIVER( daytonase )	/* 1994 */
	DRIVER( daytona93 )	/* 1993 */
	DRIVER( daytonas )	/* 1994 */
	DRIVER( daytonat )	/* 1994 */
	DRIVER( daytonata )	/* 1994 */
	DRIVER( daytonam )	/* 2001 */
	DRIVER( daytonagtx )	/* 2003 */
	DRIVER( vcopa )		/* 1994 */
	DRIVER( vstrikero )	/* 1994 */
	DRIVER( doab )		/* 1996 */
	DRIVER( doaab )		/* 1996 */
	DRIVER( doaae )		/* 1996 */
	DRIVER( zerogunj )	/* 1997 */
	DRIVER( zerogunaj )	/* 1997 */
	DRIVER( fvipers )		/* 1995 */
	DRIVER( fvipersb )	/* 1995 */
	DRIVER( fvipersa )	/* 1995 */
	DRIVER( von )		/* 1995 */
	DRIVER( vonu )		/* 1995 */
	DRIVER( vonj )		/* 1995 */
	DRIVER( schamp )		/* 1996 */
	DRIVER( sfight )		/* 1996 */
	DRIVER( lastbrnx )	/* 1996 */
	DRIVER( lastbrnxu )	/* 1996 */
	DRIVER( lastbrnxj )	/* 1996 */
	DRIVER( dynamcop )	/* 1998 */
	DRIVER( dyndeka2 )	/* 1998 */
	DRIVER( dynamcopb )	/* 1998 */
	DRIVER( dyndeka2b )	/* 1998 */
	DRIVER( dynabb )		/* 1996 */
	DRIVER( dynabb97 )	/* 1997 */
	DRIVER( indy500 )		/* 1995 */
	DRIVER( indy500d )	/* 1995 */
	DRIVER( indy500to )	/* 1995 */
	DRIVER( sgt24h )		/* 1996 */
	DRIVER( overrev )		/* 1997 */
	DRIVER( overrevb )	/* 1997 */
	DRIVER( overrevba )	/* 1997 */
	DRIVER( stcc )		/* 1996 */
	DRIVER( stccb )		/* 1996 */
	DRIVER( stcca )		/* 1996 */
	DRIVER( stcco )		/* 1996 */
	DRIVER( waverunr )	/* 1996 */
	DRIVER( skisuprg )	/* 1996 */
	DRIVER( bel )		/* 1997 */
	DRIVER( hotd )		/* 1997 */
	DRIVER( hotdo )		/* 1997 */
	DRIVER( segawski )	/* 1997 */
	DRIVER( topskatr )	/* 1997 */
	DRIVER( topskatru )	/* 1997 */
	DRIVER( topskatruo )	/* 1997 */
	DRIVER( topskatrj )	/* 1997 */
	DRIVER( dynamcopc )	/* 1998 */

	/* Sega NAOMI */
	DRIVER( naomi )
	DRIVER( hod2bios )
	DRIVER( f355dlx )
	DRIVER( f355bios )
	DRIVER( airlbios )
	DRIVER( naomigd )
	DRIVER( hotd2 )
	DRIVER( hotd2o )
	DRIVER( hotd2e )
	DRIVER( hotd2p )
	DRIVER( alpilot )
	DRIVER( f355 )
	DRIVER( f355p )
	DRIVER( f355twin )
	DRIVER( f355twinp )
	DRIVER( f355twn2 )
	DRIVER( dybbnao )
	DRIVER( crzytaxi )
	DRIVER( zombrvno )
	DRIVER( zombrvn )
	DRIVER( zombrvne )
	DRIVER( ringouto )
	DRIVER( ringout )
	DRIVER( alpilotj )
	DRIVER( ggram2 )
	DRIVER( tduno )
	DRIVER( vs2_2ko )
	DRIVER( vs2_2k )
	DRIVER( toyfight )
	DRIVER( smlg99 )
	DRIVER( jambo )
	DRIVER( vtennis )
	DRIVER( derbyoc )
	DRIVER( otrigger )
	DRIVER( sgtetris )
	DRIVER( dybb99 )
	DRIVER( sambaa )
	DRIVER( samba )
	DRIVER( sambap )
	DRIVER( virnbap )
	DRIVER( virnbapa )
	DRIVER( virnbao )
	DRIVER( virnba )
	DRIVER( tduno2 )
	DRIVER( 18wheelro )
	DRIVER( 18wheelr )
	DRIVER( 18wheelrt )
	DRIVER( marstv )
	DRIVER( totdo )
	DRIVER( totd )
	DRIVER( smarinef )
	DRIVER( vonot )
	DRIVER( qmegamis )
	DRIVER( shorsepb )
	DRIVER( sstrkfgt )
	DRIVER( sstrkfgta )
	DRIVER( 18wheels )
	DRIVER( 18wheelu )
	DRIVER( ntvmys )
	DRIVER( gram2000 )
	DRIVER( wwfroyal )
	DRIVER( slasho )
	DRIVER( crackndj )
	DRIVER( csmasho )
	DRIVER( csmash )
	DRIVER( tokyobus )
	DRIVER( samba2k )
	DRIVER( alienfnt )
	DRIVER( alienfnta )
	DRIVER( derbyo2k )
	DRIVER( shorsem )
	DRIVER( shorsel )
	DRIVER( shorse )
	DRIVER( wrungpo )
	DRIVER( wrungp )
	DRIVER( crakndj2 )
	DRIVER( inunoos )
	DRIVER( shors2k1 )
	DRIVER( derbyoc2 )
	DRIVER( vtenis2c )
	DRIVER( drbyocwa )
	DRIVER( drbyocwb )
	DRIVER( drbyocwc )
	DRIVER( drbyocwt )
	DRIVER( derbyocw )
	DRIVER( shootopl )
	DRIVER( shors2k2m )
	DRIVER( shors2k2s )
	DRIVER( shors2k2l )
	DRIVER( shors2k2 )
	DRIVER( anpanman2 )
	DRIVER( anpanman2a )
	DRIVER( shorsepm )
	DRIVER( shorseps )
	DRIVER( shorsepl )
	DRIVER( shorsep )
	DRIVER( oinori )
	DRIVER( shootpl )
	DRIVER( hopper )
	DRIVER( mushi2k3 )
	DRIVER( shootplm )
	DRIVER( shootplmp )
	DRIVER( kick4csh )
	DRIVER( mushike )
	DRIVER( mushikeo )
	DRIVER( mushikep )
	DRIVER( mushi2k4 )
	DRIVER( mushikk )
	DRIVER( mushikc )
	DRIVER( mushi2k5 )
	DRIVER( mushi2eo )
	DRIVER( mushik2e )
	DRIVER( zunou )
	DRIVER( mushi2k61 )
	DRIVER( mushik2k )
	DRIVER( manicpnc )
	DRIVER( pokasuka )
	DRIVER( mushi2k62 )
	DRIVER( asndynmt )
	DRIVER( asndynmto )
	DRIVER( rhytngk )
	DRIVER( mushik4e )
	DRIVER( mushik4t )
	DRIVER( shorseprvl )
	DRIVER( shorseprvr )
	DRIVER( shorseprl )
	DRIVER( shorsepr )
	DRIVER( shorseprs )
	DRIVER( dygolfp )
	DRIVER( puyofevp )
	DRIVER( vathletep )
	DRIVER( pstone )
	DRIVER( suchie3 )
	DRIVER( doa2a )
	DRIVER( doa2 )
	DRIVER( doa2m )
	DRIVER( shangril )
	DRIVER( spawn )
	DRIVER( puyoda )
	DRIVER( mvsc2u )
	DRIVER( mvsc2 )
	DRIVER( pstone2 )
	DRIVER( pstone2b )
	DRIVER( capsnk )
	DRIVER( capsnka )
	DRIVER( capsnkb )
	DRIVER( cspike )
	DRIVER( ggx )
	DRIVER( gwing2 )
	DRIVER( pjustic )
	DRIVER( pjustica )
	DRIVER( deathcoxo )
	DRIVER( deathcoxj )
	DRIVER( deathcox )
	DRIVER( gundmct )
	DRIVER( zerogu2 )
	DRIVER( sl2007 )
	DRIVER( ausfache )
	DRIVER( illvelo )
	DRIVER( mamonoro )
	DRIVER( mbaao )
	DRIVER( mbaa )
	DRIVER( radirgyn )
	DRIVER( hmgeo )
	DRIVER( wldkicksj )
	DRIVER( wldkicks )
	DRIVER( wldkicksu )
	DRIVER( toukon4 )
	DRIVER( ninjasltj )
	DRIVER( ninjaslt )
	DRIVER( ninjasltu )
	DRIVER( ninjaslta )
	DRIVER( wldkickspj )
	DRIVER( wldkickspw )
	DRIVER( gunsur2j )
	DRIVER( gunsur2 )
	DRIVER( mazanj )
	DRIVER( mazan )
	DRIVER( mazanu )
	DRIVER( confmiss )
	DRIVER( shaktam )
	DRIVER( sprtjam )
	DRIVER( slashout )
	DRIVER( spkrbtl )
	DRIVER( monkeyba )
	DRIVER( dygolf )
	DRIVER( wsbbgd )
	DRIVER( vtennisg )
	DRIVER( shaktmsp )
	DRIVER( vtennis2 )
	DRIVER( shaktamb )
	DRIVER( keyboard )
	DRIVER( lupinshoo )
	DRIVER( lupinsho )
	DRIVER( vathlete )
	DRIVER( luptype )
	DRIVER( mok )
	DRIVER( ngdup23a )
	DRIVER( ngdup23c )
	DRIVER( ngdup23e )
	DRIVER( dragntra )
	DRIVER( dragntr )
	DRIVER( puyofevj )
	DRIVER( puyofev )
	DRIVER( dragntr2 )
	DRIVER( dragntr3 )
	DRIVER( ndcfboxa )
	DRIVER( gundmgd )
	DRIVER( sfz3ugd )
	DRIVER( cvsgd )
	DRIVER( starseek )
	DRIVER( gundmxgd )
	DRIVER( cvs2mf )
	DRIVER( cvs2 )
	DRIVER( ikaruga )
	DRIVER( ggxx )
	DRIVER( cleoftp )
	DRIVER( moeru )
	DRIVER( chocomk )
	DRIVER( quizqgd )
	DRIVER( azumanga )
	DRIVER( ggxxrlo )
	DRIVER( ggxxrl )
	DRIVER( tetkiwam )
	DRIVER( shikgam2 )
	DRIVER( usagiym )
	DRIVER( bdrdown )
	DRIVER( psyvar2 )
	DRIVER( cfield )
	DRIVER( trizeal )
	DRIVER( meltyblo )
	DRIVER( meltybld )
	DRIVER( senkoo )
	DRIVER( senko )
	DRIVER( ss2005o )
	DRIVER( ss2005 )
	DRIVER( radirgyo )
	DRIVER( radirgy )
	DRIVER( ggxxsla )
	DRIVER( kurucham )
	DRIVER( undefeat )
	DRIVER( trghearto )
	DRIVER( trgheart )
	DRIVER( jingystm )
	DRIVER( senkosp )
	DRIVER( meltybo )
	DRIVER( meltyb )
	DRIVER( karous )
	DRIVER( ggxxac )
	DRIVER( takoron )
	DRIVER( wccf116 )
	DRIVER( mj1a )
	DRIVER( mj1b )
	DRIVER( mj1c )
	DRIVER( mj1d )
	DRIVER( mj1e )
	DRIVER( mj1 )
	DRIVER( wccf1dup )
	DRIVER( wccf212e )
	DRIVER( wccf2chk )
	DRIVER( wccf234j )
	DRIVER( wccf310j )
	DRIVER( wccf331e )
	DRIVER( wccf322e )
	DRIVER( wccf331j )
	DRIVER( wccf341j )
	DRIVER( wccf400j )
	DRIVER( wccf420e )

	/* Sammy Atomiswave */
	DRIVER( awbios )
	DRIVER( ggx15 )
	DRIVER( sprtshot )
	DRIVER( prem11 )
	DRIVER( sushibar )
	DRIVER( demofist )
	DRIVER( maxspeed )
	DRIVER( dolphin )
	DRIVER( kov7sprt )
	DRIVER( ggisuka )
	DRIVER( rumblefp )
	DRIVER( rangrmsn )
	DRIVER( rumblef )
	DRIVER( salmankt )
	DRIVER( kofnw )
	DRIVER( kofnwj )
	DRIVER( ftspeed )
	DRIVER( xtrmhunt )
	DRIVER( blokpong )
	DRIVER( rumblf2p )
	DRIVER( anmlbskta )
	DRIVER( anmlbskt )
	DRIVER( waidrive )
	DRIVER( vfurlong )
	DRIVER( mirstad )
	DRIVER( rumblef2 )
	DRIVER( ngbc )
	DRIVER( ngbcj )
	DRIVER( samsptk )
	DRIVER( kofxi )
	DRIVER( fotns )
	DRIVER( mslug6 )
	DRIVER( xtrmhnt2 )
	DRIVER( dirtypig )
	DRIVER( claychal )
	DRIVER( basschalo )
	DRIVER( basschal )

	/* Sega Model 3 Games */

	/* Step 1.0 */
	DRIVER( vf3 )		/* 1996 */
	DRIVER( vf3c )		/* 1996 */
	DRIVER( vf3tb )		/* 1996 */
	DRIVER( bassdx )	/* 1997 */
	DRIVER( getbassur )	/* 1997 */
	DRIVER( getbass )	/* 1997 */

	/* Step 1.5 */
	DRIVER( scud )		/* 1996 */
	DRIVER( scudau )	/* 1996 */
	DRIVER( scudplus )	/* 1997 */
	DRIVER( lostwsga )	/* 1997 */
	DRIVER( vs215 )		/* 1997 */
	DRIVER( lemans24 )	/* 1997 */
	DRIVER( vs29815 )	/* 1998 */

	/* Step 2.0 */
	DRIVER( vs2 )		/* 1997 */
	DRIVER( harley )	/* 1997 */
	DRIVER( harleya )	/* 1997 */
	DRIVER( srally2 )	/* 1998 */
	DRIVER( srally2dx )	/* 1998 */
	DRIVER( von2 )		/* 1998 */
	DRIVER( von254g )	/* 1998 */
	DRIVER( fvipers2 )	/* 1998 */
	DRIVER( vs298 )		/* 1998 */
	DRIVER( vs2v991 )	/* 1998 */
	DRIVER( vs299 )		/* 1998 */

	/* Step 2.1 */
	DRIVER( daytona2 )	/* 1998 */
	DRIVER( dayto2pe )	/* 1998 */
	DRIVER( dirtdvls )	/* 1998 */
	DRIVER( dirtdvlsau )	/* 1998 */
	DRIVER( swtrilgy )	/* 1998 */
	DRIVER( swtrilgya )	/* 1998 */
	DRIVER( spikeout )	/* 1998 */
	DRIVER( spikeofe )	/* 1999 */
	DRIVER( eca )		/* 1999 */
	DRIVER( ecau )		/* 1999 */


	/* Deniam games */
	/* they run on Sega System 16 video hardware */
	DRIVER( logicpro )	/* (c) 1996 Deniam */
	DRIVER( croquis )	/* (c) 1996 Deniam (Germany) */
	DRIVER( croquisg )	/* (c) 1996 Deniam (Germany) */
	DRIVER( karianx )	/* (c) 1996 Deniam */
	DRIVER( logicpr2 )	/* (c) 1997 Deniam (Japan) */


/*
 * Deniam is a Korean company (http://deniam.co.kr).
 *
 * Game list:
 * Title            System     Date
 * ---------------- ---------- ----------
 * GO!GO!           deniam-16b 1995/10/11
 * Logic Pro        deniam-16b 1996/10/20
 * Karian Cross     deniam-16b 1997/04/17
 * LOTTERY GAME     deniam-16c 1997/05/21
 * Logic Pro 2      deniam-16c 1997/06/20
 * Propose          deniam-16c 1997/06/21
 * BOMULEUL CHAJARA SEGA ST-V  1997/04/11
 */

	/* System C games */
	DRIVER( bloxeedc )	/* (c) 1989 Sega / Elorg */
	DRIVER( bloxeedu )	/* (c) 1989 Sega / Elorg */
	DRIVER( columns )	/* (c) 1990 Sega */
	DRIVER( columnsu )	/* (c) 1990 Sega */
	DRIVER( columnsj )	/* (c) 1990 Sega */
	DRIVER( columns2 )	/* (c) 1990 Sega */
	DRIVER( column2j )	/* (c) 1990 Sega */

	/* System C-2 games */
	DRIVER( borench )	/* (c) 1990 Sega */
	DRIVER( tfrceac )	/* (c) 1990 Sega / Technosoft */
	DRIVER( tfrceacj )	/* (c) 1990 Sega / Technosoft */
	DRIVER( tfrceacb )	/* bootleg */
        DRIVER( tfrceacjpb )   /* Prototype Bootleg */
	DRIVER( twinsqua )	/* (c) 1991 Sega */
	DRIVER( soniccar )
	DRIVER( ribbit )	/* (c) 1991 Sega */
        DRIVER( ssonicbr )      /* (c) 1992 Sega (Unreleased) */
        DRIVER( ooparts )       /* (c) 1992 Sega (Unreleased) */
	DRIVER( tantr )		/* (c) 1992 Sega */
	DRIVER( tantrkor )	/* (c) 1992 Sega */
	DRIVER( tantrbl )	/* bootleg */
	DRIVER( tantrbl2 )	/* bootleg */
	DRIVER( wwpajero )
	DRIVER( sonicfgt )
	DRIVER( puyo )		/* (c) 1992 Sega / Compile */
	DRIVER( puyobl )	/* bootleg */
	DRIVER( puyoj )		/* (c) 1992 Sega / Compile */
	DRIVER( puyoja )	/* (c) 1992 Sega / Compile */
	DRIVER( ichir )		/* (c) 1994 Sega */
	DRIVER( ichirk )	/* (c) 1994 Sega */
	DRIVER( ichirj )	/* (c) 1994 Sega */
	DRIVER( ichirjbl )	/* bootleg */
	DRIVER( stkclmns )	/* (c) 1994 Sega */
	DRIVER( stkclmnsj )	/* (c) 1994 Sega */
	DRIVER( puyopuy2 )	/* (c) 1994 Compile + Sega license */
	DRIVER( puyopuy2e )	/* bootleg, English translation */
	DRIVER( potopoto )	/* (c) 1994 Sega */
	DRIVER( zunkyou )	/* (c) 1994 Sega */
	DRIVER( headonch )      /* (c) 1994 Sega (Unreleased) */

	/* Atlus Print Club 'Games' C-2 board */
	DRIVER( pclubj )
	DRIVER( pclubjv2 )
	DRIVER( pclubjv4 )
	DRIVER( pclubjv5 )

	/* Mega Drive Y-BOX hardware */
	DRIVER( puckpkmn )
	DRIVER( jingling )
	DRIVER( puckpkmnb )
	DRIVER( jzth )
	DRIVER( songjang )
	DRIVER( shuifeng )

	DRIVER( topshoot )	/* (c) 1995 Sun Mixing */
	DRIVER( sbubsm )	/* (c) 1996 Sun Mixing */
	/* Sega Mega Drive arcade bootlegs (megadriv_acbl.c) */
	DRIVER( aladmdb )	/* (c) 1993 bootleg / Sega */
	DRIVER( sonic2mb )	/* (c) 1993 bootleg / Sega */
	DRIVER( sonic3mb )	/* (c) 1993 bootleg / Sega */
	DRIVER( barek2mb )	/* (c) 1994 bootleg / Sega */
	DRIVER( barek3mba )	/* (c) 1994 bootleg / Sega */
	DRIVER( twinktmb )	/* (c) 1993 bootleg / Sega */
	DRIVER( jparkmb )	/* (c) 1993 bootleg / Sega */
	DRIVER( barekch )	/* (c) 1994 bootleg */
	DRIVER( bk3ssrmb )	/* (c) 1994 bootleg / Sega */
	DRIVER( srssf2mb )	/* (c) 1994 bootleg / Sega */
	DRIVER( biohzdmb )	/* (c) 1995 bootleg / Sega */
	DRIVER( mk3mdb )	/* (c) 1996 bootleg / Midway */
	DRIVER( ssf2mdb )	/* (c) 1994 bootleg / Capcom */
	DRIVER( srmdb )		/* (c) 1993 bootleg / Konami */
	DRIVER( barek3mb )	/* (c) 1994 bootleg / Sega */
	DRIVER( barek2ch )	/* (c) 1994 bootleg */
	DRIVER( contrambc )	/* (c) 1995 bootleg (Conny / Chuangyi) */
	DRIVER( sidepmbc )	/* (c) 1995 bootleg (Conny) */
	DRIVER( 3in1mbc )	/* (c) 1995 bootleg (Conny) */
	DRIVER( barek3mbc )	/* (c) 1995 bootleg (Conny) */
	DRIVER( mickeycmb )	/* (c) 1996 bootleg (Conny) */

	/* Sega MegaTech, the number shown is on the label of the instruction rom */
 	DRIVER( megatech )
	DRIVER( mt_beast )	/* 01 */
	DRIVER( mt_shar2 )	/* 02 */
	DRIVER( mt_stbld )	/* 03 */
	DRIVER( mt_ggolf )	/* 04 */
	DRIVER( mt_gsocr )	/* 05 */
						/* 06 */
	DRIVER( mt_asyn )	/* 07 */
	DRIVER( mt_shnbi )	/* 08 */
						/* 09 */
	DRIVER( mt_aftrb )	/* 10 */
	DRIVER( mt_tfor2 )	/* 11 */
						/* 12 */
	DRIVER( mt_astro )	/* 13 */
						/* 14 */
						/* 15 */
						/* 16 */
						/* 17 */
						/* 18 */
						/* 19 */
	DRIVER( mt_lastb )	/* 20 */
	DRIVER( mt_wcsoc )	/* 21 */
	DRIVER( mt_tetri )	/* 22 */
	DRIVER( mt_gng )	/* 23 */
	DRIVER( mt_shang )	/* 24 */
	DRIVER( mt_gaxe )	/* 25 */
						/* 26 */
	DRIVER( mt_mystd )	/* 27 */
	DRIVER( mt_revsh )	/* 28 */
	DRIVER( mt_parlg )	/* 29 */
						/* 30 */
	DRIVER( mt_tgolf )	/* 31 */
						/* 32 */
						/* 33 */
						/* 34 */
	DRIVER( mt_tlbba )	/* 35 */
	DRIVER( mt_cols )	/* 36 */
						/* 37 */
	DRIVER( mt_eswat )	/* 38 */
	DRIVER( mt_smgp )	/* 39 */
	DRIVER( mt_mwalk )	/* 40 */
	DRIVER( mt_crack )	/* 41 */
						/* 42 */
						/* 43 */
	DRIVER( mt_arrow )	/* 44 */
						/* 45 */
						/* 46 */
	DRIVER( mt_astrm )	/* 47 */
						/* 48 */
	DRIVER( mt_bbros )	/* 49 */
						/* 50 */
						/* 51 */
	DRIVER( mt_sonic )	/* 52 */
	DRIVER( mt_sonia )	/* ^^ */
	DRIVER( mt_fshrk )	/* 53 */
						/* 54 */
						/* 55 */
						/* 56 */
	DRIVER( mt_gaxe2 )	/* 57 */
	DRIVER( mt_stf )	/* 58 */
						/* 59 */
	DRIVER( mt_kcham )	/* 60 */
						/* 61 */
	DRIVER( mt_soni2 )	/* 62 */

	/* Sega MegaPlay */
	DRIVER( megaplay )
	DRIVER( mp_sonic )	/* 01 */
	DRIVER( mp_gaxe2 )	/* 02 */
	DRIVER( mp_gaxe2a )	/* 02 */
	DRIVER( mp_gslam )	/* 03 */
	DRIVER( mp_twcup )	/* 04 */
	DRIVER( mp_sor2 )	/* 05 */
	DRIVER( mp_bio )	/* 06 */
	DRIVER( mp_soni2 )	/* 07 */
						/* 08 */
	DRIVER( mp_shnb3 )	/* 09 */
	DRIVER( mp_gunhe )	/* 10 */
	DRIVER( mp_mazin )	/* 11 */
	DRIVER( mp_col3 )	/* ?? */

	/* Data East "Burger Time hardware" games */
	DRIVER( progolf )
	DRIVER( lnc )		/* (c) 1981 */
	DRIVER( zoar )		/* (c) 1982 */
	DRIVER( btime )		/* (c) 1982 */
	DRIVER( btime2 )	/* (c) 1982 */
	DRIVER( btimem )	/* (c) 1982 + Midway */
	DRIVER( cookrace )	/* bootleg */
	DRIVER( protenn )
	DRIVER( wtennis )	/* bootleg 1982 */
	DRIVER( brubber )	/* (c) 1982 */
	DRIVER( bnjm )		/* (c) 1982 + Midway */
	DRIVER( caractn )	/* bootleg */
	DRIVER( disco )		/* (c) 1982 */
	DRIVER( discof )	/* (c) 1982 */
	DRIVER( sdtennis )	/* (c) 1983 */
	DRIVER( mmonkey )	/* (c) 1982 Technos Japan + Roller Tron */

		/* cassette system, parent is decocass */
	DRIVER( decocass )
	DRIVER( ctsttape )	/* ? */
	DRIVER( cterrani )	/* 04 (c) 1981 */
	DRIVER( cnebula )	/* 06 (c) 1981 */
	DRIVER( castfant )	/* 07 (c) 1981 */
	DRIVER( ctower )	/* 08 (c) 1981 */
	DRIVER( csuperas )	/* 09 (c) 1981 */
	DRIVER( clocknch )	/* 11 (c) 1981 */
	DRIVER( cfboy0a1 )	/* 12 (c) 1981 */
	DRIVER( cprogolf )	/* 13 (c) 1981 */
	DRIVER( cluckypo )	/* 15 (c) 1981 */
	DRIVER( ctisland )	/* 16 (c) 1981 */
	DRIVER( ctisland2 )	/* 16 (c) 1981 */
	DRIVER( ctisland3 )	/* 16? (c) 1981 */
	DRIVER( cdiscon1 )	/* 19 (c) 1982 */
	DRIVER( csweetht )	/* ?? (c) 1982, clone of disco no 1 */
	DRIVER( ctornado )	/* 20 (c) 1982 */
	DRIVER( cmissnx )	/* 21 (c) 1982 */
	DRIVER( cptennis )	/* 22 (c) 1982 */
	DRIVER( cexplore )	/* ?? (c) 1982 */
	DRIVER( cbtime )	/* 26 (c) 1982 */
	DRIVER( cadanglr )      /* 25 (c) 1982 */
        DRIVER( cfishing )      /* 25 (c) 1982 */
	DRIVER( cburnrub )	/* ?? (c) 1982 */
	DRIVER( cburnrub2 )	/* ?? (c) 1982 */
	DRIVER( cbnj )		/* 27 (c) 1982 */
	DRIVER( cgraplop )	/* 28 (c) 1983 */
	DRIVER( cgraplop2 )	/* 28? (c) 1983 */
	DRIVER( clapapa )	/* 29 (c) 1983 */
	DRIVER( clapapa2 )	/* 29 (c) 1983 */ /* this one doesn't display lapapa anyehere */
	DRIVER( cskater )	/* 30 (c) 1983 */
	DRIVER( cnightst )	/* 32 (c) 1983 */
	DRIVER( cnightst2 )	/* 32 (c) 1983 */
	DRIVER( cpsoccer )	/* 33 (c) 1983 */
	DRIVER( csdtenis )	/* 34 (c) 1983 */
	DRIVER( cprobowl )	/* ?? (c) 1983 */
	DRIVER( cscrtry )	/* 38 (c) 1984 */
	DRIVER( cscrtry2 )	/* 38 (c) 1984 */
	DRIVER( cppicf )	/* 39 (c) 1984 */
	DRIVER( cppicf2 )	/* 39 (c) 1984 */
	DRIVER( cfghtice )	/* 40 (c) 1984 */
	DRIVER( coozumou )	/* 41 (c) 1984 */
	DRIVER( cbdash )	/* 44 (c) 1985 */
		/* the following don't work at all */
	DRIVER( chwy )		/* ?? (c) 198? */
	DRIVER( cflyball )	/* ?? (c) 198? */
	DRIVER( czeroize )	/* ?? (c) 198? */

	/* other Data East games */
	DRIVER( madalien )	/* (c) 1980 */
	DRIVER( astrof )	/* (c) [1980?] */
	DRIVER( astrof2 )	/* (c) [1980?] */
	DRIVER( astrof3 )	/* (c) [1980?] */
	DRIVER( abattle )	/* Sidam */
	DRIVER( abattle2 )	/* Sidam */
	DRIVER( afire )		/* Rene Pierre */
	DRIVER( acombat )	/* bootleg */
	DRIVER( sstarbtl )	/* bootleg */
	DRIVER( tomahawk )	/* (c) [1980?] */
	DRIVER( tomahawk1 )	/* (c) [1980?] */
	DRIVER( prosoccr )	/* (c) 1983 */
	DRIVER( prosport )	/* (c) 1983 */
	DRIVER( boomrang )	/* (c) 1983 */
	DRIVER( kamikcab )	/* (c) 1984 */
	DRIVER( yellowcbb )	/* bootleg */
	DRIVER( liberate )	/* (c) 1984  Data East Corporation */
	DRIVER( dualaslt )	/* (c) 1984  Data East USA (US) */
	DRIVER( liberateb )	/* bootleg */
	DRIVER( bwings )	/* (c) 1984 */
	DRIVER( bwingso )	/* (c) 1984 */
	DRIVER( bwingsa )	/* (c) 1984 */
	DRIVER( zaviga )	/* (c) */
	DRIVER( zavigaj )	/* (c) */
	DRIVER( kchamp )	/* (c) 1984 Data East USA (US) */
	DRIVER( karatedo )	/* (c) 1984 Data East Corporation (Japan) */
	DRIVER( kchampvs )	/* (c) 1984 Data East USA (US) */
	DRIVER( karatevs )	/* (c) 1984 Data East Corporation (Japan) */
	DRIVER( compgolf )	/* (c) 1985 Data East Corporation (Japan) */
	DRIVER( compgolfo )	/* (c) 1985 Data East Corporation (Japan) */
	DRIVER( cntsteer )	/* (c) 1985 Data East Corporation */
	DRIVER( zerotrgt )	/* (c) 1985 Data East Corporation */
	DRIVER( zerotrgta )	/* (c) 1985 Data East Corporation */
	DRIVER( gekitsui )	/* (c) 1985 Data East Corporation (Japan) */
	DRIVER( tryout )	/* (c) 1985 Data East Corporation (Japan) */
	DRIVER( firetrap )	/* (c) 1986 Data East USA (US) */
	DRIVER( firetrapa )	/* (c) 1986 Data East USA (US) */
	DRIVER( firetrapbl )	/* bootleg */
	DRIVER( metlclsh )	/* (c) 1985 Data East */
	DRIVER( brkthru )	/* (c) 1986 Data East USA (US) */
	DRIVER( brkthruu )	/* (c) 1986 Data East USA (US) */
	DRIVER( brkthruj )	/* (c) 1986 Data East Corporation (Japan) */
	DRIVER( forcebrk )	/* (c) 1986 Data East Corporation (Japan) */
	DRIVER( evolution )	/* (c) 1986 Data East USA (US) */
	DRIVER( darwin )	/* (c) 1986 Data East Corporation (Japan) */
	DRIVER( shootout )	/* (c) 1985 Data East USA (US) */
	DRIVER( shootoutj )	/* (c) 1985 Data East USA (Japan) */
	DRIVER( shootoutb )	/* bootleg */
	DRIVER( sidepckt )	/* (c) 1986 Data East Corporation */
	DRIVER( sidepcktj )	/* (c) 1986 Data East Corporation */
	DRIVER( sidepcktb )	/* bootleg */
	DRIVER( chanbara )
	DRIVER( exprraid )	/* (c) 1986 Data East USA (US) */
	DRIVER( exprraidu )	/* (c) 1986 Data East USA (US) */
	DRIVER( wexpressb1 )	/* (c) 1986 Data East Corporation (World?) */
	DRIVER( wexpressb2 )	/* bootleg */
	DRIVER( wexpressb3 )	/* bootleg */
	DRIVER( pokechmp )
	DRIVER( pcktgal )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( pcktgalb )	/* bootleg */
	DRIVER( pcktgal2 )	/* (c) 1989 Data East Corporation (World?) */
	DRIVER( spool3 )	/* (c) 1989 Data East Corporation (World?) */
	DRIVER( spool3i )	/* (c) 1990 Data East Corporation + I-Vics license */
	DRIVER( battlera )	/* (c) 1988 Data East Corporation (World) */
	DRIVER( bldwolf )	/* (c) 1988 Data East USA (US) */
	DRIVER( actfancr )	/* (c) 1989 Data East Corporation (World) */
	DRIVER( actfancr2 )	/* (c) 1989 Data East Corporation (World) */
	DRIVER( actfancr1 )	/* (c) 1989 Data East Corporation (World) */
	DRIVER( actfancrj )	/* (c) 1989 Data East Corporation (Japan) */
	DRIVER( triothep )	/* (c) 1989 Data East Corporation (World) */
	DRIVER( triothepj )	/* (c) 1989 Data East Corporation (Japan) */

	/* Data East 8-bit games */
	DRIVER( lastmisn )	/* (c) 1986 Data East USA (US) */
	DRIVER( lastmisnu6 )	/* (c) 1986 Data East USA (US) */
	DRIVER( lastmisnu5 )	/* (c) 1986 Data East USA (US) */
	DRIVER( lastmisnj )	/* (c) 1986 Data East Corporation (Japan) */
	DRIVER( shackled )	/* (c) 1986 Data East USA (US) */
	DRIVER( breywood )	/* (c) 1986 Data East Corporation (Japan) */
	DRIVER( csilver )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( csilverj )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( ghostb )	/* (c) 1987 Data East USA (US) */
	DRIVER( ghostb2a )	/* (c) 1987 Data East USA (US) */
	DRIVER( ghostb3 )	/* (c) 1987 Data East USA (US) */
	DRIVER( meikyuh )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( srdarwin )	/* (c) 1987 Data East Corporation (World) */
	DRIVER( srdarwinj )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( gondo )		/* (c) 1987 Data East USA (US) */
	DRIVER( gondou )	/* (c) 1987 Data East USA (US) */
	DRIVER( makyosen )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( garyoret )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( cobracom )	/* (c) 1988 Data East Corporation (World) */
	DRIVER( cobracomj )	/* (c) 1988 Data East Corporation (Japan) */
	DRIVER( oscar )		/* (c) 1988 Data East USA (US) */
	DRIVER( oscaru )	/* (c) 1988 Data East USA (US) */
	DRIVER( oscarj2 )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( oscarj1 )	/* (c) 1987 Data East Corporation (Japan) */

	/* Data East 16-bit games */
	DRIVER( karnov )	/* (c) 1987 Data East USA (US) */
	DRIVER( karnov5u )	/* (c) 1987 Data East USA (US) */
	DRIVER( karnovj )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( wndrplnt )	/* (c) 1987 Data East Corporation (Japan) */
	DRIVER( chelnov )	/* (c) 1988 Data East USA (World) */
	DRIVER( chelnovu )	/* (c) 1988 Data East USA (US) */
	DRIVER( chelnovj )	/* (c) 1988 Data East Corporation (Japan) */
		/* the following ones all run on similar hardware */
	DRIVER( hbarrel )	/* (c) 1987 Data East USA (US) */
	DRIVER( hbarrelua )	/* (c) 1987 Data East USA (US) */
	DRIVER( baddudes )	/* (c) 1988 Data East USA (US) */
	DRIVER( drgninja )	/* (c) 1988 Data East Corporation (Japan) */
	DRIVER( birdtry )	/* (c) 1988 Data East Corporation (Japan) */
	DRIVER( robocop )	/* (c) 1988 Data East Corporation (World) */
	DRIVER( robocopw )	/* (c) 1988 Data East Corporation (World) */
	DRIVER( robocopj )	/* (c) 1988 Data East Corporation (Japan) */
	DRIVER( robocopu )	/* (c) 1988 Data East USA (US) */
	DRIVER( robocopu0 )	/* (c) 1988 Data East USA (US) */
	DRIVER( robocopb )	/* bootleg */
	DRIVER( bandit )
	DRIVER( hippodrm )	/* (c) 1989 Data East USA (US) */
	DRIVER( ffantasyj )	/* (c) 1989 Data East Corporation (Japan) */
	DRIVER( ffantasya )	/* (c) 1989 Data East Corporation (Japan) */
	DRIVER( slyspy3 )	/* (c) 1989 Data East USA (US) */
	DRIVER( slyspy2 )	/* (c) 1989 Data East USA (US) */
	DRIVER( secretag )	/* (c) 1989 Data East Corporation (World) */
	DRIVER( secretab )	/* bootleg */
	DRIVER( midres )	/* (c) 1989 Data East Corporation (World) */
	DRIVER( midresu )	/* (c) 1989 Data East USA (US) */
	DRIVER( midresj )	/* (c) 1989 Data East Corporation (Japan) */
	DRIVER( bouldash )	/* (c) 1990 Data East Corporation (World) */
	DRIVER( bouldashj )	/* (c) 1990 Data East Corporation (Japan) */
		/* end of similar hardware */
	DRIVER( stadhero )	/* (c) 1988 Data East Corporation (Japan) */
	DRIVER( madmotor )	/* (c) [1989] Mitchell */
		/* All these games have a unique code stamped on the mask roms */
	DRIVER( vaportra )	/* MAA (c) 1989 Data East Corporation (World) */
	DRIVER( vaportrau )	/* MAA (c) 1989 Data East Corporation (US) */
	DRIVER( kuhga )		/* MAA (c) 1989 Data East Corporation (Japan) */
	DRIVER( cbuster )	/* MAB (c) 1990 Data East Corporation (World) */
	DRIVER( cbusterw )	/* MAB (c) 1990 Data East Corporation (World) */
	DRIVER( cbusterj )	/* MAB (c) 1990 Data East Corporation (Japan) */
	DRIVER( twocrudea )	/* MAB (c) 1990 Data East USA (US) */
	DRIVER( darkseal )	/* MAC (c) 1990 Data East Corporation (World) */
	DRIVER( darkseal1 )	/* MAC (c) 1990 Data East Corporation (World) */
	DRIVER( darksealj )	/* MAC (c) 1990 Data East Corporation (Japan) */
	DRIVER( gatedoom )	/* MAC (c) 1990 Data East Corporation (US) */
	DRIVER( gatedoom1 )	/* MAC (c) 1990 Data East Corporation (US) */
	DRIVER( edrandy )	/* MAD (c) 1990 Data East Corporation (World) */
	DRIVER( edrandy2 )	/* MAD (c) 1990 Data East Corporation (World) */
	DRIVER( edrandyj )	/* MAD (c) 1990 Data East Corporation (Japan) */
	DRIVER( supbtime )	/* MAE (c) 1990 Data East Corporation (World) */
	DRIVER( supbtimej )	/* MAE (c) 1990 Data East Corporation (Japan) */
	DRIVER( mutantf )	/* MAF (c) 1992 Data East Corporation (World) */
	DRIVER( mutantf4 )	/* MAF (c) 1992 Data East Corporation (World) */
	DRIVER( deathbrd )	/* MAF (c) 1992 Data East Corporation (Japan) */
	DRIVER( cninja )	/* MAG (c) 1991 Data East Corporation (World) */
	DRIVER( cninjau )	/* MAG (c) 1991 Data East Corporation (US) */
	DRIVER( joemac )	/* MAG (c) 1991 Data East Corporation (Japan) */
	DRIVER( stoneage )	/* bootleg */
	DRIVER( robocop2 )	/* MAH (c) 1991 Data East Corporation (World) */
	DRIVER( robocop2ua )	/* MAH (c) 1991 Data East Corporation (US) */
	DRIVER( robocop2j )	/* MAH (c) 1991 Data East Corporation (Japan) */
	DRIVER( thndzone )	/* MAJ (c) 1991 Data East Corporation (World) */
	DRIVER( thndzonea )	/* MAJ (c) 1991 Data East Corporation (World) */
	DRIVER( dassault )	/* MAJ (c) 1991 Data East Corporation (US) */
	DRIVER( dassault4 )	/* MAJ (c) 1991 Data East Corporation (US) */
	DRIVER( chinatwn )	/* MAK (c) 1991 Data East Corporation (Japan) */
	DRIVER( rohga )		/* MAM (c) 1991 Data East Corporation (Asia/Euro) */
	DRIVER( rohga1 )	/* MAM (c) 1991 Data East Corporation (Asia/Euro) */
	DRIVER( rohga2 )	/* MAM (c) 1991 Data East Corporation (Asia/Euro) */
	DRIVER( rohgah )	/* MAM (c) 1991 Data East Corporation (Hong Kong) */
	DRIVER( rohgau )	/* MAM (c) 1991 Data East Corporation (US) */
	DRIVER( wolffang )	/* MAM (c) 1991 Data East Corporation (Japan) */
	DRIVER( hangzo )	/*     (c) 1992 Hot B */
	DRIVER( schmeisr )	/*     (c) 1993 Hot B */
	DRIVER( captaven )	/* MAN (c) 1991 Data East Corporation (Asia) */
	DRIVER( captavena )	/* MAN (c) 1991 Data East Corporation (Asia) */
	DRIVER( captavene )	/* MAN (c) 1991 Data East Corporation (UK) */
	DRIVER( captavenu )	/* MAN (c) 1991 Data East Corporation (US) */
	DRIVER( captavenuu )	/* MAN (c) 1991 Data East Corporation (US) */
	DRIVER( captavenj )	/* MAN (c) 1991 Data East Corporation (Japan) */
				/* MAO ?? */
	DRIVER( tumblep )	/* MAP (c) 1991 Data East Corporation (World) */
	DRIVER( tumblepj )	/* MAP (c) 1991 Data East Corporation (Japan) */
	DRIVER( tumbleb )	/* bootleg */
	DRIVER( tumbleb2 )	/* bootleg */
	DRIVER( jumpkids )	/* (c) 1993 Comad */
	DRIVER( jumppop )	/* (c) 2001 ESD */
	DRIVER( pangpang )	/* (c) 1994 Dong Gue La Mi Ltd. */
	DRIVER( fncywld )	/* (c) 1996 Unico */
	DRIVER( htchctch )	/* (c) 1995 SemiCom */
	DRIVER( cookbib )	/* (c) 1995 SemiCom */
	DRIVER( chokchok )	/* (c) 1995 SemiCom */
	DRIVER( metlsavr )	/* (c) 1994 */
	DRIVER( magicbal )
	DRIVER( wlstar )
	DRIVER( carket )
	DRIVER( wondl96 )
	DRIVER( bcstry )	/* (c) 199? SemiCom */
	DRIVER( bcstrya )	/* (c) 199? SemiCom */
	DRIVER( semibase )	/* (c) 199? SemiCom */
	DRIVER( suprtrio )	/* (c) 1994 GameAce */
    DRIVER( sdfight )   /* (c) 1996 SemiCom */
    DRIVER( magipur )   /* (c) 1996 Unico */
	DRIVER( lemmings )	/* prototype (c) 1991 Data East USA (US) */
				/* MAQ ?? */
	DRIVER( dragngun )	/* MAR (c) 1992 Data East Corporation (US) */
	DRIVER( wizdfire )	/* MAS (c) 1992 Data East Corporation (Over Sea v2.1) */
	DRIVER( wizdfirea )	/* MAS (c) 1992 Data East Corporation (Over Sea v1.0) */
	DRIVER( wizdfireu )	/* MAS (c) 1992 Data East Corporation (US) */
	DRIVER( darkseal2 )	/* MAS (c) 1992 Data East Corporation (Japan) */
	DRIVER( funkyjet )	/* MAT (c) 1992 Mitchell */
	DRIVER( funkyjeta )	/* MAT (c) 1992 Mitchell */
	DRIVER( funkyjetj )	/* MAT (c) 1992 Mitchell */
				/* MAU ?? */
	DRIVER( nitrobal )	/* MAV (c) 1992 Data East Corporation (World set 1) */
	DRIVER( nitrobala )	/* MAV (c) 1992 Data East Corporation (World set 2) */
	DRIVER( nitrobalb )	/* MAV (c) 1992 Data East Corporation (World set 3) */
	DRIVER( gunball )	/* MAV (c) 1992 Data East Corporation (Japan) */
				/* MAW ?? */
				/* MAX ?? */
	DRIVER( dietgo )	/* MAY (c) 1993 */
	DRIVER( dietgoea )	/* MAY (c) 1993 */
	DRIVER( dietgoeb )	/* MAY (c) 1993 */
	DRIVER( dietgou )	/* MAY (c) 1993 */
	DRIVER( dietgoj )	/* MAY (c) 1993 */
	DRIVER( pktgaldx )	/* MAZ (c) 1993 Data East (Euro v3.00) */
	DRIVER( pktgaldxj )	/* MAZ (c) 1993 */
	DRIVER( pktgaldxb )	/* bootleg */
				/* MBA ?? */
				/* MBB ?? */
				/* MBC ?? */
	DRIVER( boogwing )	/* MBD (c) 1992 */
	DRIVER( boogwinga )	/* MBD (c) 1992 */
	DRIVER( ragtime )	/* MBD (c) 1992 */
	DRIVER( dblewing )	/* MBE (c) 1993 Mitchell */
	DRIVER( dblewingb )	/* MBE (c) 1994 Mitchell */
	DRIVER( fghthist )	/* MBF (c) 1993 Data East Corporation (World) */
	DRIVER( fghthista )	/* MBF (c) 1993 Data East Corporation (World) */
	DRIVER( fghthistuc )	/* MBF (c) 1993 Data East Corporation (US) */
	DRIVER( fghthistub )	/* MBF (c) 1993 Data East Corporation (US) */
	DRIVER( hvysmsh )	/* MBG */
	DRIVER( hvysmshj )	/* MBG */
	DRIVER( nslasher )	/* MBH (c) 1993 Data East Corporation */
	DRIVER( nslasherj )	/* MBH (c) 1993 Data East Corporation (Japan) */
	DRIVER( nslashers )	/* MBH (c) 1993 Data East Corporation (Japan) */
	DRIVER( nslasheru )	/* MBH (c) 1993 Data East Corporation (USA) */
				/* MBI ?? */
				/* MBJ ?? */
				/* MBK ?? */
				/* MBL ?? */
	DRIVER( lockload )	/* MBM (c) 1994 Data East Corporation (US) */
	DRIVER( lockloadu )	/* MBM (c) 1994 Data East Corporation (US) */
	DRIVER( joemacr )	/* MBN (c) 1994 */
	DRIVER( joemacra )	/* MBN (c) 1994 */
				/* MBO ?? */
				/* MBP ?? */
				/* MBQ ?? */
	DRIVER( tattass )	/* prototype (c) 1994 Data East Pinball (US) */
	DRIVER( tattasso )	/* prototype (c) 1994 Data East Pinball (US) */
	DRIVER( tattassa )	/* prototype (c) 1994 Data East Pinball (Asia) */
	DRIVER( charlien )	/* MBR (c) 1994 Mitchell */
				/* MBS ?? */
				/* MBT ?? */
				/* MBU ?? */
				/* MBV ?? */
				/* MBW ?? */
	DRIVER( wcvol95 )	/* MBX (c) 1993 Data East */
	DRIVER( wcvol95j )	/* MBX (c) 1993 Data East */
				/* MBY ?? */
	DRIVER( backfire )	/* MBZ (c) 1995 */
	DRIVER( backfirea )	/* MBZ (c) 1995 */
				/* MCA ?? */
	DRIVER( prtytime )	/* MCB (c) 1995 Mitchell */
	DRIVER( gangonta )	/* MCB (c) 1995 Mitchell */
	DRIVER( chainrec )	/* MCC (c) 1994 */
	DRIVER( magdrop )	/* MCC (c) 1995 Data East */
	DRIVER( magdropp )	/* MCC (c) 1995 Data East */
				/* MCD ?? */
				/* MCE Dunk Dream 95/Hoops96 See MLC games below */
	DRIVER( osman )		/* MCF (c) 1996 Mitchell */
	DRIVER( candance )	/* MCF (c) 1996 Mitchell */
	DRIVER( sotsugyo )	/*     (c) 1995 Mitchell (Atlus license) */
	DRIVER( sshangha )	/*     (c) 1992 Hot-B */
	DRIVER( sshanghaj )	/*     (c) 1992 Hot-B */
	DRIVER( sshanghab )	/* bootleg */

	/* Data East MLC Games */
	DRIVER( hoops96 )	/* MCE (c) 1996 Data East Corporation */
	DRIVER( ddream95 )	/* MCE (c) 1996 Data East Corporation */
	DRIVER( hoops95 )	/* MCE (c) 1996 Data East Corporation */
	DRIVER( avengrgs )	/* MCG (c) 1995 Data East Corporation (World) */
	DRIVER( avengrgsj )	/* MCG (c) 1995 Data East Corporation (Japan) */
	DRIVER( skullfng )	/* MCH (c) 1996 Data East Corporation (Japan) */
	DRIVER( skullfngj )	/* MCH (c) 1996 Data East Corporation (Japan) */
	DRIVER( stadhr96 )	/* MCM (c) 1996 Data East */
	DRIVER( stadhr96j )	/* MCM (c) 1996 Data East */

	/* Tehkan / Tecmo games (Tehkan became Tecmo in 1986) */
	DRIVER( senjyo )	/* (c) 1983 Tehkan */
	DRIVER( starforc )	/* (c) 1984 Tehkan */
	DRIVER( starforce )	/* (c) 1984 Tehkan */
	DRIVER( megaforc )	/* (c) 1984 Tehkan */
	DRIVER( megaforcu )	/* (c) 1985 Tehkan + Video Ware license */
	DRIVER( baluba )	/* (c) 1986 Able Corp. */
	DRIVER( bombjack )	/* (c) 1984 Tehkan */
	DRIVER( bombjack2 )	/* (c) 1984 Tehkan */
	DRIVER( pbaction )	/* (c) 1985 Tehkan */
	DRIVER( pbactiont )	/* (c) 1985 Tehkan */
	DRIVER( pbaction2 )	/* (c) 1985 Tehkan */
				/* 6009 Tank Busters */
	DRIVER( ponttehk )	/* 6011 - (c) 1985 Tehkan */
	DRIVER( lvpoker )	/* ???? - (c) 1985 Tehkan */
	DRIVER( lvcards )	/* (c) 1985 Tehkan */
	DRIVER( tehkanwc )	/* (c) 1985 Tehkan */
	DRIVER( gridiron )	/* (c) 1985 Tehkan */
	DRIVER( teedoff )	/* 6102 - (c) 1986 Tecmo */
	DRIVER( teedoffj )	/* 6102 - (c) 1986 Tecmo */
	DRIVER( solomon )	/* (c) 1986 Tecmo */
	DRIVER( solomonj )	/* (c) 1986 Tecmo */
	DRIVER( rygar )		/* 6002 - (c) 1986 Tecmo */
	DRIVER( rygar3 )	/* 6002 - (c) 1986 Tecmo */
	DRIVER( rygarj )	/* 6002 - (c) 1986 Tecmo */
	DRIVER( gemini )	/* (c) 1987 Tecmo */
	DRIVER( geminij )	/* (c) 1987 Tecmo */
        DRIVER( backfirt )	/* 6217 - (c) 1988 Tecmo */
        DRIVER( backfirtb )	/* 6217 - (c) 1988 Tecmo */
	DRIVER( silkworm )	/* 6217 - (c) 1988 Tecmo */
	DRIVER( silkwormj )	/* 6217 - (c) 1988 Tecmo */
	DRIVER( tbowl )		/* 6206 - (c) 1987 Tecmo */
	DRIVER( tbowlj )	/* 6206 - (c) 1987 Tecmo */
	DRIVER( shadoww )	/* 6215 - (c) 1988 Tecmo (World) */
	DRIVER( shadowwa )	/* 6215 - (c) 1988 Tecmo (World) */
	DRIVER( gaiden )	/* 6215 - (c) 1988 Tecmo (US) */
	DRIVER( ryukendn )	/* 6215 - (c) 1989 Tecmo (Japan) */
	DRIVER( wildfang )	/* (c) 1989 Tecmo */
	DRIVER( tknight )	/* (c) 1989 Tecmo */
	DRIVER( stratof )	/* (c) 1991 Tecmo */
	DRIVER( raiga )		/* (c) 1991 Tecmo */
	DRIVER( drgnbowl )	/* (c) 1992 Nics */
	DRIVER( twcup90 )	/* (c) 1989 Tecmo */
	DRIVER( twcup90a )	/* (c) 1989 Tecmo */
	DRIVER( twcup90t )	/* (c) 1989 Tecmo */
	DRIVER( twcup90b1 )		/* bootleg */
	DRIVER( spbactn )	/* 9002 - (c) 1991 Tecmo */
	DRIVER( spbactnj )	/* 9002 - (c) 1991 Tecmo */
	DRIVER( fstarfrc )	/* (c) 1992 Tecmo */
	DRIVER( ginkun )	/* (c) 1995 Tecmo */
        DRIVER( deroon )        /* (c) 1996 Tecmo */
	DRIVER( deroon2 )       /* (c) 1996 Tecmo */
	DRIVER( tkdensho )		/* (c) 1996 Tecmo */
	DRIVER( tkdenshoa )		/* (c) 1996 Tecmo */

	/* Konami bitmap games */
	DRIVER( tutankhm )	/* GX350 (c) 1982 Konami */
	DRIVER( tutankhms )	/* GX350 (c) 1982 Stern */
	DRIVER( junofrst )	/* GX310 (c) 1983 Konami */
	DRIVER( junofrstg )	/* GX310 (c) 1983 Konami + Gottlieb license */

	/* Konami games */
	DRIVER( pooyan )	/* GX320 (c) 1982 */
	DRIVER( pooyans )	/* GX320 (c) 1982 Stern */
	DRIVER( pootan )	/* bootleg */
	DRIVER( chkun )
	DRIVER( bikkuric )
	DRIVER( timeplt )	/* GX393 (c) 1982 */
	DRIVER( timepltc )	/* GX393 (c) 1982 + Centuri license*/
	DRIVER( timeplta )	/* GX393 (c) 1982 + Atari license*/
	DRIVER( spaceplt )	/* bootleg */
	DRIVER( psurge )	/* (c) 1988 unknown (NOT Konami) */
	DRIVER( megazone )	/* GX319 (c) 1983 */
	DRIVER( megazonei )	/* GX319 (c) 1983 */
	DRIVER( megazoneb )	/* GX319 (c) 1983 */
	DRIVER( megazonej )	/* GX319 (c) 1983 + Kosuka */
	DRIVER( megazoneh )	/* GX319 (c) 1983 + Kosuka */
	DRIVER( megazonea )	/* GX319 (c) 1983 + Interlogic / Kosuka */
	DRIVER( pandoras )	/* GX328 (c) 1984 + Interlogic */
	DRIVER( gyruss )	/* GX347 (c) 1983 */
	DRIVER( gyrussce )	/* GX347 (c) 1983 + Centuri license */
	DRIVER( venus )		/* bootleg */
	DRIVER( trackfld )	/* GX361 (c) 1983 */
	DRIVER( trackfldc )	/* GX361 (c) 1983 + Centuri license */
	DRIVER( hyprolym )	/* GX361 (c) 1983 */
	DRIVER( hyprolymba )	/* bootleg */
	DRIVER( atlantol )	/* bootleg */
	DRIVER( wizzquiz )	/* (c) 1985 Konami */
	DRIVER( reaktor )
	DRIVER( wizzquiza )	/* (c) 1985 Zilec-Zenitone */
	DRIVER( mastkin )	/* (c) 1988 Du Tech */
	DRIVER( rocnrope )	/* GX364 (c) 1983 */
	DRIVER( rocnropek )	/* GX364 (c) 1983 + Kosuka */
	DRIVER( circusc )	/* GX380 (c) 1984 */
	DRIVER( circusc3 )	/* GX380 (c) 1984 */
	DRIVER( circusc4 )	/* GX380 (c) 1984 */
	DRIVER( circuscc )	/* GX380 (c) 1984 + Centuri license */
	DRIVER( circusce )	/* GX380 (c) 1984 + Centuri license */
	DRIVER( tp84 )		/* GX388 (c) 1984 */
	DRIVER( tp84a )		/* GX388 (c) 1984 */
	DRIVER( tp84b )		/* GX388 (c) 1984 */
	DRIVER( hyperspt )	/* GX330 (c) 1984 + Centuri */
	DRIVER( hpolym84 )	/* GX330 (c) 1984 */
	DRIVER( sbasketb )	/* GX405 (c) 1984 */
	DRIVER( sbasketg )	/* GX405 (c) 1984 */
	DRIVER( sbaskete )	/* GX405 (c) 1984 */
	DRIVER( sbasketh )	/* GX405 (c) 1984 */
	DRIVER( mikie )		/* GX469 (c) 1984 */
	DRIVER( mikiej )	/* GX469 (c) 1984 */
	DRIVER( mikiehs )	/* GX469 (c) 1984 */
	DRIVER( roadf )		/* GX461 (c) 1984 */
	DRIVER( roadf2 )	/* GX461 (c) 1984 */
	DRIVER( yiear )		/* GX407 (c) 1985 */
	DRIVER( yieari )	/* GX407 (c) 1985 */
	DRIVER( yiearg )	/* GX407 (c) 1985 */
	DRIVER( kicker )	/* GX477 (c) 1985 */
	DRIVER( shaolins )	/* GX477 (c) 1985 */
	DRIVER( pingpong )	/* GX555 (c) 1985 */
	DRIVER( merlinmm )	/* (c) 1986 Zilec-Zenitone */
	DRIVER( gberet )	/* GX577 (c) 1985 */
	DRIVER( rushatck )	/* GX577 (c) 1985 */
	DRIVER( mrgoemon )	/* GX621 (c) 1986 (Japan) */
	DRIVER( jailbrek )	/* GX507 (c) 1986 */
	DRIVER( manhatan )	/* GX507 (c) 1986 (Japan) */
	DRIVER( scotrsht )	/* GX545 (c) 1985 */
	DRIVER( finalizr )	/* GX523 (c) 1985 */
	DRIVER( finalizrb )	/* bootleg */
	DRIVER( ironhors )	/* GX560 (c) 1986 */
	DRIVER( ironhorsh )	/* GX560 (c) 1986 */
	DRIVER( dairesya )	/* GX560 (c) 1986 (Japan) */
	DRIVER( farwest )
	DRIVER( jackal )	/* GX631 (c) 1986 (World) */
	DRIVER( topgunr )	/* GX631 (c) 1986 (US) */
	DRIVER( jackalj )	/* GX631 (c) 1986 (Japan) */
	DRIVER( topgunbl )	/* bootleg */
	DRIVER( ddribble )	/* GX690 (c) 1986 */
	DRIVER( contra )	/* GX633 (c) 1987 */
	DRIVER( contra1 )	/* GX633 (c) 1987 */
	DRIVER( contrab )	/* bootleg */
	DRIVER( contraj )	/* GX633 (c) 1987 (Japan) */
	DRIVER( contraj1 )	/* bootleg */
	DRIVER( gryzor1 )	/* GX633 (c) 1987 */
	DRIVER( combatsc )	/* GX611 (c) 1988 */
	DRIVER( combatsct )	/* GX611 (c) 1987 */
	DRIVER( combatscj )	/* GX611 (c) 1987 (Japan) */
	DRIVER( bootcamp )	/* GX611 (c) 1987 */
	DRIVER( combatscb )	/* bootleg */
	DRIVER( rockrage )	/* GX620 (c) 1986 (World?) */
	DRIVER( rockragea )	/* GX620 (c) 1986 (Prototype?) */
	DRIVER( rockragej )	/* GX620 (c) 1986 (Japan) */
	DRIVER( mx5000 )	/* GX669 (c) 1987 */
	DRIVER( mx5000r )	/* GX669 (c) 1987 */
	DRIVER( flkatck )	/* GX669 (c) 1987 (Japan) */
	DRIVER( fastlane )	/* GX752 (c) 1987 */
	DRIVER( tricktrp )	/* GX771 (c) 1987 */
	DRIVER( labyrunr )	/* GX771 (c) 1987 (Japan) */
	DRIVER( labyrunrk )	/* GX771 (c) 1987 (Japan) */
	DRIVER( thehustl )	/* GX765 (c) 1987 (Japan) */
	DRIVER( thehustlj )	/* GX765 (c) 1987 (Japan) */
	DRIVER( rackemup )	/* GX765 (c) 1987 */
	DRIVER( battlnts )	/* GX777 (c) 1987 */
	DRIVER( battlntsj )	/* GX777 (c) 1987 (Japan) */
	DRIVER( bladestl )	/* GX797 (c) 1987 */
	DRIVER( bladestle )	/* GX797 (c) 1987 */
	DRIVER( hcastle )	/* GX768 (c) 1988 */
	DRIVER( hcastlek )	/* GX768 (c) 1988 */
	DRIVER( akumajou )	/* GX768 (c) 1988 (Japan) */
	DRIVER( akumajoun )	/* GX768 (c) 1988 (Japan) */
	DRIVER( ajax )		/* GX770 (c) 1987 */
	DRIVER( typhoon )	/* GX770 (c) 1987 */
	DRIVER( ajaxj )		/* GX770 (c) 1987 (Japan) */
	DRIVER( scontra )	/* GX775 (c) 1988 */
	DRIVER( scontraj )	/* GX775 (c) 1988 (Japan) */
	DRIVER( thunderx )	/* GX873 (c) 1988 */
	DRIVER( thunderxa )	/* GX873 (c) 1988 */
	DRIVER( thunderxb )	/* GX873 (c) 1988 */
	DRIVER( thunderxj )	/* GX873 (c) 1988 (Japan) */
	DRIVER( mainevt )	/* GX799 (c) 1988 */
	DRIVER( mainevto )	/* GX799 (c) 1988 */
	DRIVER( mainevt2p )	/* GX799 (c) 1988 */
	DRIVER( ringohja )	/* GX799 (c) 1988 (Japan) */
	DRIVER( devstors )	/* GX890 (c) 1988 */
	DRIVER( devstorsx )	/* GX890 (c) 1988 */
	DRIVER( devstorsv )	/* GX890 (c) 1988 */
	DRIVER( garuka )	/* GX890 (c) 1988 (Japan) */
	DRIVER( ddboy )
	DRIVER( divebomb )
	DRIVER( 88games )	/* GX861 (c) 1988 */
	DRIVER( konami88 )	/* GX861 (c) 1988 */
	DRIVER( hypsptsp )	/* GX861 (c) 1988 (Japan) */
	DRIVER( gbusters )	/* GX878 (c) 1988 */
	DRIVER( crazycop )	/* GX878 (c) 1988 (Japan) */
	DRIVER( crimfght )	/* GX821 (c) 1989 (US) */
	DRIVER( crimfghtu )	/* GX821 (c) 1989 (US) */
	DRIVER( crimfghtj )	/* GX821 (c) 1989 (Japan) */
	DRIVER( spy )		/* GX857 (c) 1989 (World) */
	DRIVER( spyu )		/* GX857 (c) 1989 (US) */
	DRIVER( bottom9 )	/* GX891 (c) 1989 */
	DRIVER( bottom9n )	/* GX891 (c) 1989 */
	DRIVER( mstadium )	/* GX891 (c) 1989 (Japan) */
	DRIVER( blockhl )	/* GX973 (c) 1989 */
	DRIVER( quarth )	/* GX973 (c) 1989 (Japan) */
	DRIVER( aliens )	/* GX875 (c) 1990 (World) */
	DRIVER( aliens2 )	/* GX875 (c) 1990 (World) */
	DRIVER( aliens3 )	/* GX875 (c) 1990 (World) */
	DRIVER( aliensu )	/* GX875 (c) 1990 (US) */
	DRIVER( aliensj )	/* GX875 (c) 1990 (Japan) */
	DRIVER( aliensj2 )	/* GX875 (c) 1990 (Japan) */
	DRIVER( suratk )	/* GX911 (c) 1990 (World) */
	DRIVER( suratka )	/* GX911 (c) 1990 (Asia) */
	DRIVER( suratkj )	/* GX911 (c) 1990 (Japan) */
	DRIVER( parodius )	/* GX955 (c) 1990 (World) */
	DRIVER( parodiusj )	/* GX955 (c) 1990 (Japan) */
	DRIVER( rollerg )	/* GX999 (c) 1991 (US) */
	DRIVER( rollergj )	/* GX999 (c) 1991 (Japan) */
	DRIVER( simpsons )	/* GX072 (c) 1991 */
	DRIVER( simpsons4pe )	/* GX072 (c) 1991 */
	DRIVER( simpsons2p )	/* GX072 (c) 1991 */
	DRIVER( simpsons2p2 )	/* GX072 (c) 1991 */
	DRIVER( simpsons2pj )	/* GX072 (c) 1991 (Japan) */
	DRIVER( esckids )	/* GX975 (c) 1991 (Asia) */
	DRIVER( esckidsj )	/* GX975 (c) 1991 (Japan) */
	DRIVER( vendetta )	/* GX081 (c) 1991 (World) */
	DRIVER( vendettar )	/* GX081 (c) 1991 (World) */
	DRIVER( vendetta2pw )	/* GX081 (c) 1991 (World) */
	DRIVER( vendetta2pu )	/* GX081 (c) 1991 (Asia) */
	DRIVER( vendetta2pd )	/* GX081 (c) 1991 (Asia) */
	DRIVER( vendetta2pp )	/* GX081 (c) 1991 (Japan) */
	DRIVER( mogura )	/* GX141 (c) 1991 */
	DRIVER( wecleman )	/* GX602 (c) 1986 */
	DRIVER( weclemana )	/* GX602 (c) 1986 */
	DRIVER( hotchase )	/* GX763 (c) 1988 */
	DRIVER( chqflag )	/* GX717 (c) 1988 */
	DRIVER( chqflagj )	/* GX717 (c) 1988 (Japan) */
	DRIVER( fiveside )
	DRIVER( ultraman )	/* GX910 (c) 1991 Banpresto/Bandai */
	DRIVER( hexion )	/* GX122 (c) 1992 */
	DRIVER( lethalen )	/* GX191 (c) 1992 */
	DRIVER( lethalenj )	/* GX191 (c) 1992 */

	/* Konami "Nemesis hardware" games */
	DRIVER( nemesis )	/* GX456 (c) 1985 */
	DRIVER( nemesisuk )	/* GX456 (c) 1985 */
	DRIVER( konamigt )	/* GX561 (c) 1985 */
	DRIVER( salamand )	/* GX587 (c) 1986 */
	DRIVER( salamandj )	/* GX587 (c) 1986 */
	DRIVER( lifefrce )	/* GX587 (c) 1986 (US) */
	DRIVER( lifefrcej )	/* GX587 (c) 1986 (Japan) */
	DRIVER( blkpnthr )	/* GX604 (c) 1987 (Japan) */
	DRIVER( citybomb )	/* GX787 (c) 1987 (World) */
	DRIVER( citybombj )	/* GX787 (c) 1987 (Japan) */
	DRIVER( kittenk )	/* GX712 (c) 1988 */
	DRIVER( nyanpani )	/* GX712 (c) 1988 (Japan) */
	DRIVER( hcrash )	/* GX790 (c) 1987 */
	DRIVER( hcrashc )	/* GX790 (c) 1987 */

	/* GX400 BIOS based games */
	DRIVER( rf2 )		/* GX561 (c) 1985 */
	DRIVER( twinbee )	/* GX412 (c) 1985 */
	DRIVER( gradius )	/* GX456 (c) 1985 */
	DRIVER( gwarrior )	/* GX578 (c) 1985 */

	/* Konami "Twin 16" games */
	DRIVER( devilw )	/* GX687 (c) 1987 */
	DRIVER( darkadv )	/* GX687 (c) 1987 */
	DRIVER( majuu )		/* GX687 (c) 1987 (Japan) */
	DRIVER( vulcan )	/* GX785 (c) 1988 */
	DRIVER( vulcana )	/* GX785 (c) 1988 */
	DRIVER( vulcanb )	/* GX785 (c) 1988 */
	DRIVER( gradius2 )	/* GX785 (c) 1988 (Japan) */
	DRIVER( gradius2a )	/* GX785 (c) 1988 (Japan) */
	DRIVER( gradius2b )	/* GX785 (c) 1988 (Japan) */
	DRIVER( cuebrickj )	/* GX903 (c) 1989 (Japan) */
	DRIVER( fround )	/* GX870 (c) 1988 */
	DRIVER( froundl )	/* GX870 (c) 1988 */
	DRIVER( hpuncher )	/* GX870 (c) 1988 (Japan) */
	DRIVER( miaj )		/* GX808 (c) 1989 (Japan) */

	/* (some) Konami 68000 games */
	DRIVER( cuebrick )	/* GX903 (c) 1989 */
	DRIVER( mia )		/* GX808 (c) 1989 */
	DRIVER( mia2 )		/* GX808 (c) 1989 */
	DRIVER( tmnt )		/* GX963 (c) 1989 (World) */
	DRIVER( tmntu )		/* GX963 (c) 1989 (US) */
	DRIVER( tmntub )	/* GX963 (c) 1989 (US) */
	DRIVER( tmht )		/* GX963 (c) 1989 (UK) */
	DRIVER( tmntj )		/* GX963 (c) 1990 (Japan) */
	DRIVER( tmht2p )	/* GX963 (c) 1989 (UK) */
	DRIVER( tmnt2pj )	/* GX963 (c) 1990 (Japan) */
	DRIVER( tmnt2po )	/* GX963 (c) 1989 (Oceania) */
	DRIVER( punkshot )	/* GX907 (c) 1990 (US) */
	DRIVER( punkshot2 )	/* GX907 (c) 1990 (US) */
	DRIVER( punkshotj )	/* GX907 (c) 1990 (Japan) */
	DRIVER( lgtnfght )	/* GX939 (c) 1990 (World) */
	DRIVER( lgtnfghtu )	/* GX939 (c) 1990 (US) */
	DRIVER( trigon )	/* GX939 (c) 1990 (Japan) */
	DRIVER( blswhstl )	/* GX060 (c) 1991 */
	DRIVER( detatwin )	/* GX060 (c) 1991 (Japan) */
	DRIVER( glfgreat )	/* GX061 (c) 1991 */
	DRIVER( glfgreatj )	/* GX061 (c) 1991 (Japan) */
	DRIVER( tmnt2 )		/* GX063 (c) 1991 (US) */
	DRIVER( tmnt22pu )	/* GX063 (c) 1991 (US) */
	DRIVER( tmnt2a )	/* GX063 (c) 1991 (Asia) */
	DRIVER( ssriders )	/* GX064 (c) 1991 (World) */
	DRIVER( ssridersebd )	/* GX064 (c) 1991 (World) */
	DRIVER( ssridersebc )	/* GX064 (c) 1991 (World) */
	DRIVER( ssridersuda )	/* GX064 (c) 1991 (US) */
	DRIVER( ssriderseaa )	/* GX064 (c) 1991 (US) */
	DRIVER( ssridersuac )	/* GX064 (c) 1991 (US) */
	DRIVER( ssridersubc )	/* GX064 (c) 1991 (US) */
	DRIVER( ssridersabd )	/* GX064 (c) 1991 (Asia) */
	DRIVER( ssridersadd )	/* GX064 (c) 1991 (Asia) */
	DRIVER( ssridersjbd )	/* GX064 (c) 1991 (Japan) */
	DRIVER( ssridersb )	/* bootleg */
	DRIVER( xmen )		/* GX065 (c) 1992 (US) */
	DRIVER( xmenu )		/* GX065 (c) 1992 (US) */
	DRIVER( xmen2pa )	/* GX065 (c) 1992 (World) */
	DRIVER( xmen2pj )	/* GX065 (c) 1992 (Japan) */
	DRIVER( xmen6p )	/* GX065 (c) 1992 */
	DRIVER( xmen6pu )	/* GX065 (c) 1992 */
	DRIVER( xexex )		/* GX067 (c) 1991 (World) */
	DRIVER( xexexa )	/* GX067 (c) 1991 (AAA) */
	DRIVER( xexexj )	/* GX067 (c) 1991 (Japan) */
	DRIVER( asterix )	/* GX068 (c) 1992 (World) */
	DRIVER( asterixeac )	/* GX068 (c) 1992 (World) */
	DRIVER( asterixeaa )	/* GX068 (c) 1992 (World) */
	DRIVER( gijoe )		/* GX069 (c) 1991 (World) */
	DRIVER( gijoeu )	/* GX069 (c) 1991 (US) */
	DRIVER( gijoej )	/* GX069 (c) 1991 (Japan) */
	DRIVER( thndrx2 )	/* GX073 (c) 1991 (Japan) */
	DRIVER( thndrx2j )	/* GX073 (c) 1991 (Japan) */
	DRIVER( thndrx2a )	/* GX073 (c) 1991 (Asia) */
	DRIVER( prmrsocr )	/* GX101 (c) 1993 (Europe) */
	DRIVER( prmrsocrj )	/* GX101 (c) 1993 (Japan) */
	DRIVER( qgakumon )	/* GX248 (c) 1993 (Japan) */
	DRIVER( moomesa )	/* GX151 (c) 1992 (World) */
	DRIVER( moomesauab )	/* GX151 (c) 1992 (US) */
	DRIVER( moomesaaab )	/* GX151 (c) 1992 (US) */
	DRIVER( moomesabl )	/* bootleg */
	DRIVER( bucky )		/* GX173 (c) 1992 (World) */
	DRIVER( buckyuab )	/* GX173 (c) 1992 (US) */
	DRIVER( gaiapols )	/* GX123 (c) 1993 (Europe) */
	DRIVER( gaiapolsu )	/* GX123 (c) 1993 (US) */
	DRIVER( gaiapolsj )	/* GX123 (c) 1993 (Japan) */
	DRIVER( mystwarr )	/* GX128 (c) 1993 (World) */
	DRIVER( mystwarru )	/* GX128 (c) 1993 (US) */
	DRIVER( viostorm )	/* GX168 (c) 1993 (Europe) */
	DRIVER( viostormeb )	/* GX168 (c) 1993 (Europe) */
	DRIVER( viostormub )	/* GX168 (c) 1993 (US) */
	DRIVER( viostormj )	/* GX168 (c) 1993 (Japan) */
	DRIVER( viostorma )	/* GX168 (c) 1993 (Asia) */
	DRIVER( mmaulers )	/* GX170 (c) 1993 (Europe) */
	DRIVER( dadandrn )	/* GX170 (c) 1993 (Japan) */
	DRIVER( metamrph )	/* GX224 (c) 1993 (Europe) */
	DRIVER( metamrphu )	/* GX224 (c) 1993 (US) */
	DRIVER( metamrphj )	/* GX224 (c) 1993 (Japan) */
	DRIVER( mtlchamp )	/* GX234 (c) 1993 (World) */
	DRIVER( mtlchamp1 )	/* GX234 (c) 1993 (World) */
	DRIVER( mtlchampu1 )	/* GX234 (c) 1993 (US) */
	DRIVER( mtlchampj )	/* GX234 (c) 1993 (Japan) */
	DRIVER( mtlchampa )	/* GX234 (c) 1993 (Japan) */
	DRIVER( rungun )	/* GX247 (c) 1993 (World) */
	DRIVER( runguna )	/* GX247 (c) 1993 (World) */
	DRIVER( rungunb )	/* GX247 (c) 1993 (World) */
	DRIVER( rungunuabd )	/* GX247 (c) 1993 (US) */
	DRIVER( rungunuba )	/* GX247 (c) 1993 (US) */
	DRIVER( slmdunkj )	/* GX247 (c) 1993 (Japan) */
	DRIVER( dbz )		/* (c) 1993 Banpresto */
	DRIVER( dbza )		/* (c) 1993 Banpresto */
	DRIVER( dbz2 )		/* (c) 1994 Banpresto */
	DRIVER( bishi )		/* GX575 (c) 1996 (Japan) */
	DRIVER( sbishi )	/* GX675 (c) 1998 (Japan) */
	DRIVER( tgtpanic )

	/* Konami dual 68000 games */
	DRIVER( overdriv )	/* GX789 (c) 1990 */
	DRIVER( overdriva )	/* GX789 (c) 1990 */
	DRIVER( gradius3 )	/* GX945 (c) 1989 (Japan) */
	DRIVER( gradius3ja )	/* GX945 (c) 1989 (Japan) */
	DRIVER( gradius3a )	/* GX945 (c) 1989 (Asia) */

	/* Konami 68020 games */
	DRIVER( plygonet )	/* GX305 (c) 1993 */
	DRIVER( polynetw )

	/* Konami System GX games */
	DRIVER( konamigx )

	/* GX Type 1 */
	DRIVER( racinfrc )	/* GX250 (c) 1994 */
	DRIVER( racinfrcu )	/* GX250 (c) 1994 */
	DRIVER( opengolf )	/* GX218 (c) 1994 */
	DRIVER( opengolf2 )	/* GX218 (c) 1994 */
	DRIVER( ggreats2 )	/* GX218 (c) 1994 */

	/* GX Type 2 */
	DRIVER( le2 )		/* GX312 (c) 1994 */
	DRIVER( le2u )		/* GX312 (c) 1994 */
	DRIVER( le2j )		/* GX312 (c) 1994 */
	DRIVER( fantjour )	/* GX321 (c) 1994 */
	DRIVER( gokuparo )	/* GX321 (c) 1994 (Japan) */
	DRIVER( crzcross )	/* GX315 (c) 1994 */
	DRIVER( puzldama )	/* GX315 (c) 1994 (Japan) */
	DRIVER( dragoona )	/* GX417 (c) 1995 (Asia) */
	DRIVER( dragoonj )	/* GX417 (c) 1995 (Japan) */
	DRIVER( tbyahhoo )	/* GX424 (c) 1995 (Japan) */
	DRIVER( tkmmpzdm )	/* GX515 (c) 1995 (Japan) */
	DRIVER( salmndr2 )	/* GX521 (c) 1996 (Japan) */
	DRIVER( sexyparo )	/* GX533 (c) 1996 (Japan) */
	DRIVER( daiskiss )	/* GX535 (c) 1996 (Japan) */
	DRIVER( tokkae )	/* GX615 (c) 1996 (Japan) */
	DRIVER( winspike )	/* GX705 (c) 1997 EAA */
	DRIVER( winspikej )	/* GX705 (c) 1997 JAA */

	/* GX Type 3 */
	DRIVER( soccerss )	/* GX427 (c) 1994 */
	DRIVER( soccerssja )	/* GX427 (c) 1994 */
	DRIVER( soccerssa )	/* GX427 (c) 1994 */

	/* GX Type 4 */
	DRIVER( vsnetscr )	/* GX627 (c) 1996 */
	DRIVER( vsnetscru )	/* GX627 (c) 1996 */
	DRIVER( vsnetscrj )	/* GX627 (c) 1996 */
	DRIVER( rungun2 )	/* GX505 (c) 1996 */
	DRIVER( slamdnk2 )	/* GX505 (c) 1996 */
	DRIVER( rushhero )	/* GX605 (c) 1996 */

	/* 68k + HD */
	DRIVER( qdrmfgp )	/* GQ460 (c) 1994 (Japan) */
	DRIVER( qdrmfgp2 )	/* GE557 (c) 1995 (Japan) */

	/* DJ Main */
	DRIVER( bm1stmix )	/* GQ753 (c) 1997 (Japan) */
	DRIVER( bm2ndmix )	/* GX853 (c) 1998 (Japan) */
	DRIVER( bm2ndmixa )	/* GX853 (c) 1998 (Japan) */
	DRIVER( bmcompmx )	/* GX858 (c) 1999 (Japan) */
	DRIVER( bmcompmxb )	/* GX858 (c) 1999 (Japan) */
	DRIVER( hmcompmx )	/* GX858 (c) 1999 */
	DRIVER( bm4thmix )	/* GX847 (c) 1999 (Japan) */
	DRIVER( bm5thmix )	/* GX981 (c) 1999 (Japan */
	DRIVER( bmcorerm )	/* GXA05 (c) 1999 (Japan) */
	DRIVER( bmdct )		/* GX995 (c) 2000 (Japan) */
	DRIVER( bmcompm2 )	/* GX988 (c) 2000 (Japan) */
	DRIVER( hmcompm2 )	/* GX988 (c) 2000 */
	DRIVER( bm6thmix )	/* GXA21 (c) 2001 (Japan) */

	/* PowerPC based Konami games */
	DRIVER( thunderh )	/* GX680 (c)1996 */
	DRIVER( thunderhu )	/* GX680 (c)1996 */
	DRIVER( slrasslt )	/* GX792 (c)1996 */
	DRIVER( slrassltj )	/* GX792 (c)1996 */
	DRIVER( slrassltj1 )	/* GX672 (c)1996 */
	DRIVER( gticlub )	/* GX688 (c)1996 */
	DRIVER( gticlubu )	/* GX688 (c)1996 */
	DRIVER( gticluba )	/* GX688 (c)1996 */
	DRIVER( gticlubj )	/* GX688 (c)1996 */
	DRIVER( hangplt )	/* GX685 (c)1997 */
	DRIVER( hangpltu )	/* GX685 (c)1997 */
	DRIVER( nbapbp )	/* GX778 (c)1998 */
	DRIVER( nbaatwa )	/* GX778 (c)1998 */
	DRIVER( gradius4 )	/* GX837 (c)1999 */
	DRIVER( sscope )	/* GX830 (c)1999 */
	DRIVER( sscopeab )	/* GX830 (c)1999 */
	DRIVER( sscopeaa )	/* GX830 (c)1999 */
	DRIVER( sscope2 )	/* GX931 (c)2000 */
	DRIVER( racingj )	/* GX676 (c)1998 */
	DRIVER( racingj2 )	/* GX888 (c)1999 */
	DRIVER( thrilld )	/* GX713 (c)1998 */
	DRIVER( midnrun )	/* GX??? (c)1995 */
	DRIVER( windheat )	/* GX677 (c)1996 */
	DRIVER( windheatu )	/* GX677 (c)1996 */
	DRIVER( jetwave )	/* GX678 (c)1996 */

	/* Konami M2 games */
	DRIVER( polystar )	/* GX623 (c)1997 */
	DRIVER( totlvice )	/* ? (c)1997 */
	DRIVER( btltryst )	/* GX636 (c)1998 */
	DRIVER( heatof11 )	/* GX703 (c)1998 */
	DRIVER( evilngt )	/* GX810 (c)1998 */

	/* Exidy games */
	DRIVER( carpolo )	/* (c) 1977 */
	DRIVER( sidetrac )	/* (c) 1979 */
	DRIVER( targ )		/* (c) 1980 */
	DRIVER( targc )		/* (c) 1980 */
	DRIVER( spectar )	/* (c) 1980 */
	DRIVER( spectar1 )	/* (c) 1980 */
	DRIVER( rallys )	/* (c) 1980 Novar (bootleg?) */
	DRIVER( phantoma )	/* (c) 1980 Jeutel (bootleg?) */
	DRIVER( venture )	/* (c) 1981 */
	DRIVER( venture5a )	/* (c) 1981 */
	DRIVER( venture4 )	/* (c) 1981 */
	DRIVER( mtrap )		/* (c) 1981 */
	DRIVER( mtrap3 )	/* (c) 1981 */
	DRIVER( mtrap4 )	/* (c) 1981 */
	DRIVER( teetert )	/* (c) 1982 */
	DRIVER( pepper2 )	/* (c) 1982 */
	DRIVER( hardhat )	/* (c) 1982 */
	DRIVER( fax )		/* (c) 1983 */
	DRIVER( fax2 )		/* (c) 1983 */
	DRIVER( circus )	/* no copyright notice [1977?] */
	DRIVER( trapeze )
	DRIVER( robotbwl )	/* no copyright notice */
	DRIVER( crash )		/* Exidy [1979?] */
	DRIVER( ripcord )	/* Exidy [1977?] */
	DRIVER( starfire )	/* Exidy [1979?] */
	DRIVER( starfirea )	/* Exidy [1979?] */
	DRIVER( fireone )	/* (c) 1979 Exidy */
	DRIVER( starfir2 )	/* (c) 1979 Exidy */
	DRIVER( victory )	/* (c) 1982 */
	DRIVER( victorba )	/* (c) 1982 */
	DRIVER( topgunnr )	/* (c) 1986 */

	/* Exidy 440 games */
	DRIVER( crossbow )	/* (c) 1983 */
	DRIVER( cheyenne )	/* (c) 1984 */
	DRIVER( combat )	/* (c) 1985 */
	DRIVER( catch22 )	/* (c) 1985 */
	DRIVER( cracksht )	/* (c) 1985 */
	DRIVER( claypign )	/* (c) 1986 */
	DRIVER( chiller )	/* (c) 1986 */
	DRIVER( topsecex )	/* (c) 1986 */
	DRIVER( hitnmiss )	/* (c) 1987 */
	DRIVER( hitnmiss2 )	/* (c) 1987 */
	DRIVER( whodunit )	/* (c) 1988 */
	DRIVER( whodunit8 )	/* (c) 1988 */
	DRIVER( showdown )	/* (c) 1988 */

	/* Exidy Max-A-Flex */
	DRIVER( maxaflex )
	DRIVER( mf_achas )
	DRIVER( mf_brist )
	DRIVER( mf_flip )
	DRIVER( mf_bdash )

	/* Atari b/w games */
	DRIVER( tank8 )		/* ??????           1976/04 [6800] */
	DRIVER( tank8a )	/* ??????           1976/04 [6800] */
	DRIVER( tank8b )	/* ??????           1976/04 [6800] */
	DRIVER( tank8c )	/* ??????           1976/04 [6800] */
	DRIVER( tank8d )	/* ??????           1976/04 [6800] */
	DRIVER( cball )		/* ?????? prototype 1976/?? [6800] */
	DRIVER( copsnrob )	/* 005625           1976/07 [6502] */
	DRIVER( flyball )	/* 005629           1976/07 [6502] */
	DRIVER( flyball1 )
	DRIVER( sprint2 )	/* 005922           1976/11 [6502] */
	DRIVER( sprint2a )	/* 005922           1976/11 [6502] */
	DRIVER( sprint4 )	/* 008716           1977/12 [6502] */
	DRIVER( sprint4b )	/* 008716           1977/12 [6502] */
	DRIVER( sprint4a )	/* 008716           1977/12 [6502] */
	DRIVER( nitedrvr )	/* 006321           1976/10 [6502] */
	DRIVER( dominos )	/* 007305           1977/01 [6502] */
	DRIVER( triplhnt )	/* 008422-008791    1977/04 [6800] */
	DRIVER( sprint8 )	/* ??????           1977/05 [6800] */
	DRIVER( sprint8a )	/* ??????           1977/05 [6800] */
	DRIVER( dragrace )	/* 008505-008521    1977/06 [6800] */
	DRIVER( poolshrk )	/* 006281           1977/06 [6800] */
	DRIVER( starshp1 )	/* 007513-007531    1977/07 [6502] */
	DRIVER( starshpp )	/* 007513-007531    1977/07 [6502] */
	DRIVER( superbug )	/* 009115-009467    1977/09 [6800] */
	DRIVER( canyon )	/* 009493-009504    1977/10 [6502] */
	DRIVER( canyonp )	/* 009493-009504    1977/10 [6502] */
	DRIVER( destroyr )	/* 030131-030136    1977/10 [6800] */
	DRIVER( sprint1 )	/* 006443           1978/01 [6502] */
	DRIVER( ultratnk )	/* 009801           1978/02 [6502] */
	DRIVER( skyraid )	/* 009709           1978/03 [6502] */
	DRIVER( tourtabl )	/* 030170           1978/03 [6507] */
	DRIVER( tourtab2 )	/* 030170           1978/03 [6507] */
	DRIVER( avalnche )	/* 030574           1978/04 [6502] */
	DRIVER( cascade )	/* bootleg                         */
	DRIVER( firetrk )	/* 030926           1978/06 [6808] */
	DRIVER( skydiver )	/* 009787           1978/06 [6800] */
	/* Smokey Joe */	/* 030926           1978/07 [6502] */
	DRIVER( sbrkout )	/* 033442-033455    1978/09 [6502] */
	DRIVER( atarifb )	/* 033xxx           1978/10 [6502] */
	DRIVER( atarifb1 )	/* 033xxx           1978/10 [6502] */
	DRIVER( orbit )		/* 033689-033702    1978/11 [6800] */
	DRIVER( boxer )		/* ?????? prototype 1978    [6502] */
	DRIVER( wolfpack )	/* ?????? prototype         [6502] */
	DRIVER( mgolf )		/* ?????? prototype 1978    [6502] */
	DRIVER( videopin )	/* 034253-034267    1979/02 [6502] */
	DRIVER( videopina )
	DRIVER( solarwar )
	DRIVER( atarifb4 )	/* 034754           1979/04 [6502] */
	DRIVER( subs )		/* 033714           1979/05 [6502] */
	DRIVER( bsktball )	/* 034756-034766    1979/05 [6502] */
	DRIVER( abaseb )	/* 034711-034738    1979/06 [6502] */
	DRIVER( abaseb2 )	/* 034711-034738    1979/06 [6502] */
	DRIVER( montecar )	/* 035763-035780    1980/04 [6502] */
	DRIVER( soccer )	/* 035222-035260    1980/04 [6502] */

	/* Atari "Missile Command hardware" games */
	DRIVER( missile )	/* 035820-035825    (c) 1980 */
	DRIVER( missile2 )	/* 035820-035825    (c) 1980 */
	DRIVER( missile1 )	/* 035820-035825    (c) 1980 */
	DRIVER( suprmatk )	/*                  (c) 1980 + (c) 1981 Gencomp */
	DRIVER( suprmatkd )	/*                  (c) 1980 + (c) 1981 Gencomp */

	/* Atari vector games */
	DRIVER( llander )	/* 0345xx           no copyright notice */
	DRIVER( llander1 )	/* 0345xx           no copyright notice */
	DRIVER( asteroid )	/* 035127-035145    (c) 1979 */
	DRIVER( asteroid2 )	/* 035127-035145    (c) 1979 */
	DRIVER( asteroid1 )	/* 035127-035145    no copyright notice */
	DRIVER( asteroidb1 )	/* (bootleg) */
	DRIVER( asterock )	/* Sidam bootleg    (c) 1979 */
	DRIVER( meteorts )	/* VCC bootleg      (c) 1979 */
	DRIVER( astdelux )	/* 0351xx           (c) 1980 */
	DRIVER( astdelux2 )	/* 0351xx           (c) 1980 */
	DRIVER( bzone )		/* 0364xx           (c) 1980 */
	DRIVER( bzonea )	/* 0364xx           (c) 1980 */
	DRIVER( bzonec )	/* 0364xx           (c) 1980 */
	DRIVER( bradley )	/*     ??           (c) 1980 */
	DRIVER( redbaron )	/* 036995-037007    (c) 1980 */
	DRIVER( tempest )	/* 136002           (c) 1980 */
	DRIVER( tempest3 )	/* 136002           (c) 1980 */
	DRIVER( tempest1 )	/* 136002           (c) 1980 */
	DRIVER( tempest2 )	/* 136002           (c) 1980 */
	DRIVER( temptube )	/* (hack) */
	DRIVER( tempcax )	/* (hack) */
	DRIVER( spacduel )	/* 136006           (c) 1980 */
	DRIVER( gravitar )	/* 136010           (c) 1982 */
	DRIVER( gravitar2 )	/* 136010           (c) 1982 */
	DRIVER( gravitar1 )	/* (proto)          (c) 1982 */
	DRIVER( lunarbat )	/* (proto)          (c) 1982 */
	DRIVER( lunarba1 )	/* (proto)          (c) 1982 */
	DRIVER( quantum )	/* 136016           (c) 1982 */	/* made by Gencomp */
	DRIVER( quantum1 )	/* 136016           (c) 1982 */	/* made by Gencomp */
	DRIVER( quantump )	/* 136016           (c) 1982 */	/* made by Gencomp */
	DRIVER( bwidow )	/* 136017           (c) 1982 */
	DRIVER( starwars )	/* 136021           (c) 1983 */
	DRIVER( starwars1 )	/* 136021           (c) 1983 */
	DRIVER( starwarso )	/* 136021           (c) 1983 */
	DRIVER( mhavoc )	/* 136025           (c) 1983 */
	DRIVER( mhavoc2 )	/* 136025           (c) 1983 */
	DRIVER( mhavocp )	/* 136025           (c) 1983 */
	DRIVER( mhavocrv )	/* (hack) */
	DRIVER( alphaone )	/* (proto)          (c) 1983 */
	DRIVER( alphaonea )	/* (proto)          (c) 1983 */
	DRIVER( mhavocpex7) /* 136025           (c) 2018 */
	DRIVER( mhavocpe )
	DRIVER( esb )		/* 136031           (c) 1985 */

	/* Atari "Centipede hardware" games */
	DRIVER( warlords )	/* 037153-037159    (c) 1980 */
	DRIVER( centiped )	/* 136001           (c) 1980 */
	DRIVER( centiped3 )	/* 136001           (c) 1980 */
	DRIVER( centiped2 )	/* 136001           (c) 1980 */
	DRIVER( centipdb )	/* (bootleg) */
	DRIVER( caterplr )	/* (bootleg) */
	DRIVER( millpac )	/* Valadon */
	DRIVER( magworm )	/* (bootleg) */
	DRIVER( mazeinv )	/* (proto)			(c) 1981 */
	DRIVER( milliped )	/* 136013           (c) 1982 */
	DRIVER( qwak )	 	/* (proto)          (c) 1982 */
	DRIVER( runaway )	/* (proto)          (c) 1982 */
	DRIVER( bullsdrt )	/* (c) 1985 Shinkai */

	/* misc Atari games */
	DRIVER( tomcat )
	DRIVER( cybstorm )
	DRIVER( akkaarrh )
	DRIVER( laststar )
	DRIVER( airrace )
	DRIVER( tunhunt )	/* 136000           (c) 1979 */
	DRIVER( tunhuntc )	/* 136000           (c) 1981 */ /* licensed to / distributed by Centuri */
	DRIVER( liberatr )	/* 136012           (c) 1982 */
	DRIVER( liberatrp )	/* 136012           (c) 1982 */
	DRIVER( foodf )		/* 136020           (c) 1982 */	/* made by Gencomp */
	DRIVER( foodf2 )	/* 136020           (c) 1982 */	/* made by Gencomp */
	DRIVER( foodfc )	/* 136020           (c) 1982 */	/* made by Gencomp */
	DRIVER( ccastles )	/* 136022           (c) 1983 */
	DRIVER( ccastles3 )	/* 136022           (c) 1983 */
	DRIVER( ccastles2 )	/* 136022           (c) 1983 */
        DRIVER( ccastlesj )	/* 136022           (c) 1983 */
	DRIVER( cloak )		/* 136023           (c) 1983 */
	DRIVER( cloaksp )	/* 136023           (c) 1983 */
	DRIVER( cloakfr )	/* 136023           (c) 1983 */
	DRIVER( cloakgr )	/* 136023           (c) 1983 */
	DRIVER( cloud9 )	/* (proto)          (c) 1983 */
	DRIVER( firebeas )
	DRIVER( jedi )		/* 136030           (c) 1984 */

	/* Atari System 1 games */
	DRIVER( atarisy1 )
	DRIVER( peterpak )	/* 136028           (c) 1984 */
	/* Marble Madness */
	DRIVER( marble )	/* 136033           (c) 1984 */
	DRIVER( marble2 )	/* 136033           (c) 1984 */
	DRIVER( marble3 )	/* 136033           (c) 1984 */
	DRIVER( marble4 )	/* 136033           (c) 1984 */
	/* Indiana Jones and the Temple of Doom */
	DRIVER( indytemp )	/* 136036           (c) 1985 */
	DRIVER( indytemp2 )	/* 136036           (c) 1985 */
	DRIVER( indytemp3 )	/* 136036           (c) 1985 */
	DRIVER( indytemp4 )	/* 136036           (c) 1985 */
	DRIVER( indytempd )	/* 136036           (c) 1985 */
	/* Road Runner */
	DRIVER( roadrunn )	/* 136040           (c) 1985 */
	DRIVER( roadrunn2 )	/* 136040           (c) 1985 */
	DRIVER( roadrunn1 )	/* 136040           (c) 1985 */
	/* Road Blasters */
	DRIVER( roadblst )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblstg )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblst3 )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblstg2 )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblst2 )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblstg1 )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblst1 )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblstc )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblstcg )	/* 136048           (c) 1986, 1987 */
	DRIVER( roadblstc1 )	/* 136048           (c) 1986, 1987 */

	DRIVER( reliefs1 )

	/* Atari System 2 games */
	/* Paperboy */
	DRIVER( paperboy )	/* 136034           (c) 1984 */
	DRIVER( paperboyr2 )	/* 136034           (c) 1984 */
	DRIVER( paperboyr1 )	/* 136034           (c) 1984 */
	/* Super Sprint */
	DRIVER( ssprint )	/* 136042           (c) 1986 */
	DRIVER( ssprint3 )	/* 136042           (c) 1986 */
	DRIVER( ssprint1 )	/* 136042           (c) 1986 */
	DRIVER( ssprintg )	/* 136042           (c) 1986 */
	DRIVER( ssprintg1 )	/* 136042           (c) 1986 */
	DRIVER( ssprintf )	/* 136042           (c) 1986 */
	DRIVER( ssprints )	/* 136042           (c) 1986 */
	/* Championship Sprint */
	DRIVER( csprint )	/* 136045           (c) 1986 */
	DRIVER( csprint2 )	/* 136045           (c) 1986 */
	DRIVER( csprint1 )	/* 136045           (c) 1986 */
	DRIVER( csprintg )	/* 136045           (c) 1986 */
	DRIVER( csprintg1 )	/* 136045           (c) 1986 */
	DRIVER( csprintf )	/* 136045           (c) 1986 */
	DRIVER( csprints )	/* 136045           (c) 1986 */
	DRIVER( csprints1 )	/* 136045           (c) 1986 */
	/* 720 Degrees */
	DRIVER( 720 )		/* 136047           (c) 1986 */
	DRIVER( 720r3 )		/* 136047           (c) 1986 */
	DRIVER( 720r2 )		/* 136047           (c) 1986 */
	DRIVER( 720r1 )		/* 136047           (c) 1986 */
	DRIVER( 720g )		/* 136047           (c) 1986 */
	DRIVER( 720gr1 )	/* 136047           (c) 1986 */
	/* APB. */
	DRIVER( apb )		/* 136051           (c) 1987 */
	DRIVER( apb6 )		/* 136051           (c) 1987 */
	DRIVER( apb5 )		/* 136051           (c) 1987 */
	DRIVER( apb4 )		/* 136051           (c) 1987 */
	DRIVER( apb3 )		/* 136051           (c) 1987 */
	DRIVER( apb2 )		/* 136051           (c) 1987 */
	DRIVER( apb1 )		/* 136051           (c) 1987 */
	DRIVER( apbg )		/* 136051           (c) 1987 */
	DRIVER( apbf )		/* 136051           (c) 1987 */

	/* Atari polygon games */
	DRIVER( irobot )	/* 136029           (c) 1983 */
	/* Hard Drivin' */
	DRIVER( harddriv )	/* 136052           (c) 1988 */
	DRIVER( harddrivb )	/* 136052           (c) 1988 */
	DRIVER( harddrivg )	/* 136052           (c) 1988 */
	DRIVER( harddrivj )	/* 136052           (c) 1988 */
	DRIVER( harddrivb6 )	/* 136052           (c) 1988 */
	DRIVER( harddrivj6 )	/* 136052           (c) 1988 */
	DRIVER( harddrivb5 )	/* 136052           (c) 1988 */
	DRIVER( harddrivg4 )	/* 136052           (c) 1988 */
	DRIVER( harddriv3 )	/* 136052           (c) 1988 */
	DRIVER( harddriv2 )	/* 136052           (c) 1988 */
	DRIVER( harddriv1 )	/* 136052           (c) 1988 */
	/* Hard Drivin' Compact */
	DRIVER( harddrivc )	/* 136068           (c) 1990 */
	DRIVER( harddrivcg )	/* 136068           (c) 1990 */
	DRIVER( harddrivcb )	/* 136068           (c) 1990 */
	DRIVER( harddrivc1 )	/* 136068           (c) 1990 */
	/* Stun Runner */
	DRIVER( stunrun )	/* 136070           (c) 1989 */
	DRIVER( stunrunj )	/* 136070           (c) 1989 */
	DRIVER( stunrun5 )	/* 136070           (c) 1989 */
	DRIVER( stunrune )	/* 136070           (c) 1989 */
	DRIVER( stunrun4 )	/* 136070           (c) 1989 */
	DRIVER( stunrun3 )	/* 136070           (c) 1989 */
	DRIVER( stunrun3e )	/* 136070           (c) 1989 */
	DRIVER( stunrun2 )	/* 136070           (c) 1989 */
	DRIVER( stunrun2e )	/* 136070           (c) 1989 */
	DRIVER( stunrun0 )	/* 136070           (c) 1989 */
	DRIVER( stunrunp )	/* (proto)          (c) 1989 */
	/* Race Drivin' */
	DRIVER( racedriv )	/* 136077           (c) 1990 */
	DRIVER( racedrivb )	/* 136077           (c) 1990 */
	DRIVER( racedrivg )	/* 136077           (c) 1990 */
	DRIVER( racedriv4 )	/* 136077           (c) 1990 */
	DRIVER( racedrivb4 )	/* 136077           (c) 1990 */
	DRIVER( racedrivg4 )	/* 136077           (c) 1990 */
	DRIVER( racedriv3 )	/* 136077           (c) 1990 */
	DRIVER( racedriv2 )	/* 136077           (c) 1990 */
	DRIVER( racedriv1 )	/* 136077           (c) 1990 */
	DRIVER( racedrivb1 )	/* 136077           (c) 1990 */
	DRIVER( racedrivg1 )	/* 136077           (c) 1990 */
	/* Race Drivin' Compact */
	DRIVER( racedrivc )	/* 136077           (c) 1990 */
	DRIVER( racedrivcb )	/* 136077           (c) 1990 */
	DRIVER( racedrivcg )	/* 136077           (c) 1990 */
	DRIVER( racedrivc4 )	/* 136077           (c) 1990 */
	DRIVER( racedrivcb4 )	/* 136077           (c) 1990 */
	DRIVER( racedrivcg4 )	/* 136077           (c) 1990 */
	DRIVER( racedrivc2 )	/* 136077           (c) 1990 */
	DRIVER( racedrivc1 )	/* 136077           (c) 1990 */
				/* 136086 - BMX Heat (proto) */
	/* Steel Talons */
	DRIVER( steeltal )	/* 136087           (c) 1990 */
	DRIVER( steeltalg )	/* 136087           (c) 1990 */
	DRIVER( steeltal1 )	/* 136087           (c) 1990 */
	DRIVER( steeltalp )	/* 136087           (c) 1990 */
				/* 136088 - Race Drivin' Panorama */
	/* Street Drivin' */
	DRIVER( strtdriv )	/* 136091 (proto) */
	/* Hard Drivin' Airbourne */
	DRIVER( hdrivair )	/* 136098 (proto) */
	DRIVER( hdrivair0 )	/* 136098 (proto) */

	/* later Atari games */

	/* Gauntlet Hardware */
	/* Gauntlet */
	DRIVER( gauntlet )	/* 136037           (c) 1985 */
	DRIVER( gauntlets )	/* 136037           (c) 1985 */
	DRIVER( gauntletj )	/* 136037           (c) 1985 */
	DRIVER( gauntletg )	/* 136037           (c) 1985 */
	DRIVER( gauntletj12 )	/* 136037           (c) 1985 */
	DRIVER( gauntletr9 )	/* 136037           (c) 1985 */
	DRIVER( gauntletgr8 )	/* 136037           (c) 1985 */
	DRIVER( gauntletr7 )	/* 136037           (c) 1985 */
	DRIVER( gauntletgr6 )	/* 136037           (c) 1985 */
	DRIVER( gauntletr5 )	/* 136037           (c) 1985 */
	DRIVER( gauntletr4 )	/* 136037           (c) 1985 */
	DRIVER( gauntletgr3 )	/* 136037           (c) 1985 */
	DRIVER( gauntletr2 )	/* 136037           (c) 1985 */
	DRIVER( gauntletr1 )	/* 136037           (c) 1985 */
	/* Gauntlet - 2 Player */
	DRIVER( gauntlet2p )	/* 136037           (c) 1985 */
	DRIVER( gauntlet2pj )	/* 136037           (c) 1985 */
	DRIVER( gauntlet2pg )	/* 136037           (c) 1985 */
	DRIVER( gauntlet2pr3 )	/* 136037           (c) 1985 */
	DRIVER( gauntlet2pj2 )	/* 136037           (c) 1985 */
	DRIVER( gauntlet2pg1 )	/* 136037           (c) 1985 */
	/* Gauntlet 2 */
	DRIVER( gaunt2 )	/* 136043           (c) 1986 */
	DRIVER( gaunt2g )	/* 136043           (c) 1986 */
	/* Gauntlet 2 - 2 Player */
	DRIVER( gaunt22p )	/* 136043           (c) 1986 */
	DRIVER( gaunt22p1 )	/* 136043           (c) 1986 */
	DRIVER( gaunt22pg )	/* 136043           (c) 1986 */
	/* Vindicators Part II */
	DRIVER( vindctr2 )	/* 136059           (c) 1988 */
	DRIVER( vindctr2r2 )	/* 136059           (c) 1988 */
	DRIVER( vindctr2r1 )	/* 136059           (c) 1988 */

	/* Other Hardware */

	/* Xybots */
	DRIVER( xybots )	/* 136054           (c) 1987 */
	DRIVER( xybotsg )	/* 136054           (c) 1987 */
	DRIVER( xybotsf )	/* 136054           (c) 1987 */
	DRIVER( xybots1 )	/* 136054           (c) 1987 */
	DRIVER( xybots0 )	/* 136054           (c) 1987 */
	/* Blasteroids */
	DRIVER( blstroid )	/* 136057           (c) 1987 */
	DRIVER( blstroid3 )	/* 136057           (c) 1987 */
	DRIVER( blstroid2 )	/* 136057           (c) 1987 */
	DRIVER( blstroidg )	/* 136057           (c) 1987 */
	DRIVER( blstroidh )	/* (proto)          (c) 1987 */
	/* Vindicators */
	DRIVER( vindictr )	/* 136059           (c) 1988 */
	DRIVER( vindictre )	/* 136059           (c) 1988 */
	DRIVER( vindictrg )	/* 136059           (c) 1988 */
	DRIVER( vindictre4 )	/* 136059           (c) 1988 */
	DRIVER( vindictr4 )	/* 136059           (c) 1988 */
	DRIVER( vindictre3 )	/* 136059           (c) 1988 */
	DRIVER( vindictr2 )	/* 136059           (c) 1988 */
	DRIVER( vindictr1 )	/* 136059           (c) 1988 */
	/* Toobin */
	DRIVER( toobin )	/* 136061           (c) 1988 */
	DRIVER( toobine )	/* 136061           (c) 1988 */
	DRIVER( toobing )	/* 136061           (c) 1988 */
	DRIVER( toobin2 )	/* 136061           (c) 1988 */
	DRIVER( toobin2e )	/* 136061           (c) 1988 */
	DRIVER( toobin1 )	/* 136061           (c) 1988 */
	/* Cyberball */
	DRIVER( cyberbal )	/* 136064           (c) 1989 */
	DRIVER( cyberbal2 )	/* 136064           (c) 1989 */
	DRIVER( cyberbalp )	/* 136064           (c) 1989 */
	/* Atari Tetris */
	DRIVER( atetrisc )	/* 136066           (c) 1989 */
	DRIVER( atetrisc2 )	/* 136066           (c) 1989 */
	DRIVER( atetris )	/* 136066           (c) 1988 */
	DRIVER( atetrisa )	/* 136066           (c) 1988 */
	DRIVER( atetrisb )	/* (bootleg) */
	DRIVER( atetrisb2 )	/* (bootleg) */
	/* Escape from the Planet of Robot Monsters */
	DRIVER( eprom )		/* 136069           (c) 1989 */
	DRIVER( eprom2 )	/* 136069           (c) 1989 */
    DRIVER( guts )	    /* prototype */
	/* Cyberball 2 Player */
	DRIVER( cyberbal2p )	/* 136071           (c) 1989 */
	DRIVER( cyberbal2p3 )	/* 136071           (c) 1989 */
	DRIVER( cyberbal2p2 )	/* 136071           (c) 1989 */
	DRIVER( cyberbal2p1 )	/* 136071           (c) 1989 */
	/* Skull and Crossbones */
	DRIVER( skullxbo )	/* 136072           (c) 1989 */
	DRIVER( skullxbo4 )	/* 136072           (c) 1989 */
	DRIVER( skullxbo3 )	/* 136072           (c) 1989 */
	DRIVER( skullxbo2 )	/* 136072           (c) 1989 */
	DRIVER( skullxbo1 )	/* 136072           (c) 1989 */
	/* Cyberball Tournament */
	DRIVER( cyberbalt )	/* 136073           (c) 1989 */
	DRIVER( cyberbalt1 )	/* 136073           (c) 1989 */

	DRIVER( badlands )	/* 136074           (c) 1989 */
	DRIVER( klax )		/* 136075           (c) 1989 */
	DRIVER( klax5 )		/* 136075           (c) 1989 */
	DRIVER( klax4 )		/* 136075           (c) 1989 */
	DRIVER( klaxj3 )	/* 136075           (c) 1989 (Japan) */
	DRIVER( klaxd2 )	/* 136075           (c) 1989 (Germany) */
	DRIVER( klaxp1 )	/* prototype */
	DRIVER( klaxp2 )	/* prototype */
	DRIVER( thunderj )	/* 136076           (c) 1990 */
	DRIVER( thunderja )	/* 136076           (c) 1990 */

	DRIVER( hydra )		/* 136079           (c) 1990 */
	DRIVER( hydrap )	/* (proto)          (c) 1990 */
	DRIVER( hydrap2 )	/* (proto)          (c) 1990 */
	DRIVER( pitfight )	/* 136081           (c) 1990 */
	DRIVER( pitfight6 )	/* 136081           (c) 1990 */
	DRIVER( pitfight4 )	/* 136081           (c) 1990 */
	DRIVER( pitfight3 )	/* 136081           (c) 1990 */
	DRIVER( pitfightj )	/* Japan */
	DRIVER( pitfightb )	/* bootleg */
	DRIVER( rampart )	/* 136082           (c) 1990 */
	DRIVER( rampart2p )	/* 136082           (c) 1990 */
	DRIVER( rampartj )	/* 136082           (c) 1990 (Japan) */
	DRIVER( shuuz )		/* 136083           (c) 1990 */
	DRIVER( shuuz2 )	/* 136083           (c) 1990 */
	DRIVER( marblmd2 )	/* 136084           (c) 1991 (proto) */
	DRIVER( batman )	/* 136085           (c) 1991 */
	DRIVER( roadriot )	/* 136089           (c) 1991 */
	DRIVER( roadriotb )	/* 136089           (c) 1991 */
	DRIVER( offtwall )	/* 136090           (c) 1991 */
	DRIVER( offtwallc )	/* 136090           (c) 1991 */
	DRIVER( guardian )	/* 136092           (c) 1992 */
	DRIVER( dangerex )	/* (proto)	    (c) 1992 */
	DRIVER( relief )	/* 136093           (c) 1992 */
	DRIVER( relief3 )	/* 136093           (c) 1992 */
	DRIVER( arcadecl )	/* (proto)          (c) 1992 */
	DRIVER( sparkz )	/* (proto)          (c) 1992 */
	DRIVER( motofren )	/* 136094           (c) 1992 */
	DRIVER( motofrenmd )	/* 136094           (c) 1992 */
	DRIVER( motofrenft )	/* 136094           (c) 1992 */
	DRIVER( motofrenfta )	/* 136094           (c) 1992 */
	DRIVER( motofrenmf )	/* 136094           (c) 1992 */
	DRIVER( spclords )	/* 136095           (c) 1992 */
	DRIVER( spclordsb )	/* 136095           (c) 1992 */
	DRIVER( spclordsa )	/* 136095           (c) 1992 */
	DRIVER( spclordsg )	/* 136095           (c) 1992 */
	DRIVER( rrreveng )	/*     ??           (c) 1993 */
	DRIVER( rrrevengb )	/*     ??           (c) 1993 */
	DRIVER( rrrevenga )	/*     ??           (c) 1993 */
	DRIVER( beathead )	/* (proto)          (c) 1993 */
	DRIVER( tmek )		/* 136100           (c) 1994 */
	DRIVER( tmek20 )	/* 136100           (c) 1994 */
	DRIVER( primrage )	/* 136102           (c) 1994 */
	DRIVER( primrageo )	/* 136102           (c) 1994 */
	DRIVER( primrage20 )	/* 136102           (c) 1994 */
	DRIVER( fishfren )
	DRIVER( freezeat )
	DRIVER( area51 )	/* 136105           (c) 1995 */
	DRIVER( area51ta )	/* 136105           (c) 1995 */
	DRIVER( area51a )	/* 136105           (c) 1995 */
	DRIVER( area51mx )	/* 136105           (c) 1998 */
	DRIVER( a51mxr3k )	/*     ??           (c) 1998 */
	DRIVER( maxforce )	/*     ??           (c) 1996 */
	DRIVER( maxf_102 )	/*     ??           (c) 1996 */
	DRIVER( vcircle )	/* (proto)          (c) 1996 */
	DRIVER( a51site4 )	/*     ??           (c) 1998 */

	/* SNK / Rock-ola games */
	DRIVER( sasuke )	/* [1980] Shin Nihon Kikaku (SNK) */
	DRIVER( satansat )	/* (c) 1981 SNK */
	DRIVER( zarzon )	/* (c) 1981 Taito, gameplay says SNK */
	DRIVER( vanguard )	/* (c) 1981 SNK */
	DRIVER( vanguardc )	/* (c) 1981 SNK + Centuri */
	DRIVER( vanguardj )	/* (c) 1981 SNK */
	DRIVER( fantasyg )	/* (c) 1981 SNK */
	DRIVER( fantasyu )	/* (c) 1981 Rock-ola */
	DRIVER( fantasyj )	/* (c) 1981 SNK */
	DRIVER( pballoon )	/* (c) 1982 SNK */
	DRIVER( nibbler )	/* (c) 1982 Rock-ola */
	DRIVER( nibblerp )	/* (c) 1982 Rock-ola */
	DRIVER( nibblera )	/* (c) 1982 Rock-ola */
	DRIVER( nibbler8 )	/* (c) 1982 Rock-ola */
	DRIVER( nibblero )	/* (c) 1982 Olympia */

	/*
	 * later SNK games, each game can be identified by PCB code and ROM
	 * code, the ROM code is the same between versions, and usually based
	 * upon the Japanese title.
	 */
	DRIVER( lasso )		/*       'WM' (c) 1982 */
	DRIVER( chameleo )	/* (c) 1983 Jaleco */
	DRIVER( wwjgtin )	/* (c) 1984 Jaleco / Casio */
	DRIVER( pinbo )		/* (c) 1984 Jaleco */
	DRIVER( pinboa )	/* (c) 1984 Jaleco */
	DRIVER( pinbos )	/* (c) 1985 Strike */
	DRIVER( joyfulr )	/* A2001      (c) 1983 */
	DRIVER( mnchmobl )	/* A2001      (c) 1983 + Centuri license */
	DRIVER( marvins )	/* A2003      (c) 1983 */
	DRIVER( madcrash )	/* A2005      (c) 1984 */
	DRIVER( vangrd2 )	/*            (c) 1984 */
	DRIVER( jcross )	/* .. */
	DRIVER( mainsnk )	/* fill in */
	DRIVER( canvas )	/*            (c) 1985 */
	DRIVER( sgladiat )	/* A3006      (c) 1984 */
	DRIVER( hal21 )		/*            (c) 1985 */
	DRIVER( hal21j )	/*            (c) 1985 (Japan) */
	DRIVER( aso )		/*            (c) 1985 */
	DRIVER( alphamis )	/*            (c) 1985 */
	DRIVER( tnk3 )		/* A5001      (c) 1985 */
	DRIVER( tnk3j )		/* A5001      (c) 1985 */
	DRIVER( tnk3b )		/* bootleg */
	DRIVER( athena )	/*       'UP' (c) 1986 */
	DRIVER( fitegolf )	/*       'GU' (c) 1988 */
	DRIVER( fitegolfu )	/*       'GU' (c) 1988 */
	DRIVER( countryc )	/*       'CC' (c) 1988 */
	DRIVER( ikari )		/* A5004 'IW' (c) 1986 */
	DRIVER( ikarijp )	/* A5004 'IW' (c) 1986 (Japan) */
	DRIVER( ikarijpb )	/* bootleg */
	DRIVER( victroad )	/*            (c) 1986 */
	DRIVER( dogosoke )	/*            (c) 1986 */
	DRIVER( dogosokb )	/* bootleg */
	DRIVER( gwar )		/* A7003 'GV' (c) 1987 */
	DRIVER( gwarj )		/* A7003 'GV' (c) 1987 (Japan) */
	DRIVER( gwara )		/* A7003 'GV' (c) 1987 */
	DRIVER( gwarb )		/* bootleg */
	DRIVER( bermudat )	/* A6003 'WW' (c) 1987 */
	DRIVER( bermudatj )	/* A6003 'WW' (c) 1987 */
	DRIVER( bermudata )	/* A6003 'WW' (c) 1987 */
	DRIVER( worldwar )	/* A6003 'WW' (c) 1987 */
	DRIVER( psychos )	/*       'PS' (c) 1987 */
	DRIVER( psychosj )	/*       'PS' (c) 1987 (Japan) */
	DRIVER( chopper )	/* A7003 'KK' (c) 1988 */
	DRIVER( choppera )	/* A7003 'KK' (c) 1988 */
	DRIVER( chopperb )	/* A7003 'KK' (c) 1988 */
	DRIVER( legofair )	/* A7003 'KK' (c) 1988 */
	DRIVER( fsoccer )	/*            (c) 1988 */
	DRIVER( fsoccerb )	/* bootleg */
	DRIVER( tdfever )	/* A6006 'TD' (c) 1987 */
	DRIVER( tdfeverj )	/* A6006 'TD' (c) 1987 */
	DRIVER( tdfever2 )	/* A6006 'TD'?(c) 1988 */
	DRIVER( ikari3 )	/* A7007 'IK3'(c) 1989 */
	DRIVER( ikari3u )	/* A7007 'IK3'(c) 1989 */
	DRIVER( pow )		/* A7008 'DG' (c) 1988 */
	DRIVER( powj )		/* A7008 'DG' (c) 1988 */
	DRIVER( searchar )	/* A8007 'BH' (c) 1989 */
	DRIVER( searcharu )	/* A8007 'BH' (c) 1989 */
	DRIVER( searcharj )	/* A8007 'BH' (c) 1989 */
	DRIVER( streetsm )	/* A8007 'S2' (c) 1989 */
	DRIVER( streetsm1 )	/* A7008 'S2' (c) 1989 */
	DRIVER( streetsmw )	/*            (c) 1989 */
	DRIVER( streetsmj )	/* A8007 'S2' (c) 1989 */
	DRIVER( prehisle )	/* A8003 'GT' (c) 1989 */
	DRIVER( prehisleu )	/* A8003 'GT' (c) 1989 */
	DRIVER( gensitou )	/* A8003 'GT' (c) 1989 */
	DRIVER( mechatt )	/* A8002 'MA' (c) 1989 */
	DRIVER( mechattu )	/* A8002 'MA' (c) 1989 */
	DRIVER( bbusters )	/* A9003 'BB' (c) 1989 */

	/* Electrocoin on early SNK hardware - gambling game remove once it works */
	DRIVER( dmndrby )	/* G4001 'DD' (c) 1986 */
	DRIVER( dmndrbya )	/* G4001 'DD' (c) 1986 */

	/* Hyper Neo Geo 64 */
	DRIVER( hng64 )
	DRIVER( roadedge )
	DRIVER( sams64 )
	DRIVER( xrally )
	DRIVER( bbust2 )
	DRIVER( sams64_2 )
	DRIVER( fatfurwa )
	DRIVER( buriki )

	/* Neo Geo games */
	/* the four digits number is the game ID stored at address 0x0108 of the program ROM */
	/* info on prototypes taken from http://www.members.tripod.com/fresa/proto/puzzle.htm */
 	DRIVER( neogeo )
	DRIVER( nam1975 )	/* 0001 (c) 1990 SNK */
	DRIVER( bstars )	/* 0002 (c) 1990 SNK */
	DRIVER( tpgolf )	/* 0003 (c) 1990 SNK */
	DRIVER( mahretsu )	/* 0004 (c) 1990 SNK */
	DRIVER( maglord )	/* 0005 (c) 1990 Alpha Denshi Co. */
	DRIVER( maglordh )	/* 0005 (c) 1990 Alpha Denshi Co. */
	DRIVER( ridhero )	/* 0006 (c) 1990 SNK */
	DRIVER( ridheroh )	/* 0006 (c) 1990 SNK */
	DRIVER( alpham2 )	/* 0007 (c) 1991 SNK */
				/* 0008 Sunshine (prototype) 1990 SNK */
	DRIVER( ncombat )	/* 0009 (c) 1990 Alpha Denshi Co. */
	DRIVER( ncombath )	/* 0009 (c) 1990 Alpha Denshi Co. */
	DRIVER( cyberlip )	/* 0010 (c) 1990 SNK */
	DRIVER( superspy )	/* 0011 (c) 1990 SNK */
				/* 0012 */
				/* 0013 */
	DRIVER( mutnat )	/* 0014 (c) 1992 SNK */
				/* 0015 */
	DRIVER( kotm )		/* 0016 (c) 1991 SNK */
	DRIVER( kotmh )		/* 0016 (c) 1991 SNK */
	DRIVER( sengoku )	/* 0017 (c) 1991 SNK */
	DRIVER( sengokuh )	/* 0017 (c) 1991 SNK */
	DRIVER( burningf )	/* 0018 (c) 1991 SNK */
	DRIVER( burningfh )	/* 0018 (c) 1991 SNK */
	DRIVER( lbowling )	/* 0019 (c) 1990 SNK */
	DRIVER( gpilots )	/* 0020 (c) 1991 SNK */
	DRIVER( joyjoy )	/* 0021 (c) 1990 SNK */
	DRIVER( bjourney )	/* 0022 (c) 1990 Alpha Denshi Co. */
	DRIVER( quizdais )	/* 0023 (c) 1991 SNK */
	DRIVER( lresort )	/* 0024 (c) 1992 SNK */
	DRIVER( eightman )	/* 0025 (c) 1991 SNK / Pallas */
				/* 0026 Fun Fun Brothers (prototype) 1991 Alpha */
	DRIVER( minasan )	/* 0027 (c) 1990 Monolith Corp. */
				/* 0028 Dunk Star (prototype) Sammy */
	DRIVER( legendos )	/* 0029 (c) 1991 SNK */
	DRIVER( 2020bb )	/* 0030 (c) 1991 SNK / Pallas */
	DRIVER( 2020bba )	/* 0030 (c) 1991 SNK / Pallas */
	DRIVER( 2020bbh )	/* 0030 (c) 1991 SNK / Pallas */
	DRIVER( socbrawl )	/* 0031 (c) 1991 SNK */
	DRIVER( roboarmy )	/* 0032 (c) 1991 SNK */
	DRIVER( roboarmya )	/* 0032 (c) 1991 SNK */
	DRIVER( fatfury1 )	/* 0033 (c) 1991 SNK */
	DRIVER( fbfrenzy )	/* 0034 (c) 1992 SNK */
				/* 0035 Mystic Wand (prototype) 1991 Alpha */
	DRIVER( bakatono )	/* 0036 (c) 1991 Monolith Corp. */
	DRIVER( crsword )	/* 0037 (c) 1991 Alpha Denshi Co. */
	DRIVER( trally )	/* 0038 (c) 1991 Alpha Denshi Co. */
	DRIVER( kotm2 )		/* 0039 (c) 1992 SNK */
	DRIVER( sengoku2 )	/* 0040 (c) 1993 SNK */
	DRIVER( bstars2 )	/* 0041 (c) 1992 SNK */
	DRIVER( quizdai2 )	/* 0042 (c) 1992 SNK */
	DRIVER( 3countb )	/* 0043 (c) 1993 SNK */
	DRIVER( aof )		/* 0044 (c) 1992 SNK */
	DRIVER( samsho )	/* 0045 (c) 1993 SNK */
	DRIVER( tophuntr )	/* 0046 (c) 1994 SNK */
	DRIVER( tophuntrh )	/* 0046 (c) 1994 SNK */
	DRIVER( fatfury2 )	/* 0047 (c) 1992 SNK */
	DRIVER( janshin )	/* 0048 (c) 1994 Aicom */
	DRIVER( androdun )	/* 0049 (c) 1992 Visco */
	DRIVER( ncommand )	/* 0050 (c) 1992 Alpha Denshi Co. */
	DRIVER( viewpoin )	/* 0051 (c) 1992 Sammy */
	DRIVER( ssideki )	/* 0052 (c) 1992 SNK */
	DRIVER( wh1 )		/* 0053 (c) 1992 Alpha Denshi Co. */
	DRIVER( wh1h )		/* 0053 (c) 1992 Alpha Denshi Co. */
	DRIVER( wh1ha )		/* 0053 (c) 1992 Alpha Denshi Co. */
	DRIVER( crswd2bl )      /* 0054 Crossed Swords 2  (CD only? not confirmed, MVS might exist) */
	DRIVER( csw2 )
	DRIVER( kof94 )		/* 0055 (c) 1994 SNK */
	DRIVER( aof2 )		/* 0056 (c) 1994 SNK */
	DRIVER( aof2a )		/* 0056 (c) 1994 SNK */
	DRIVER( wh2 )		/* 0057 (c) 1993 ADK */
	DRIVER( fatfursp )	/* 0058 (c) 1993 SNK */
	DRIVER( fatfurspa )	/* 0058 (c) 1993 SNK */
	DRIVER( savagere )	/* 0059 (c) 1995 SNK */
	DRIVER( fightfev )	/* 0060 (c) 1994 Viccom */
	DRIVER( fightfeva )	/* 0060 (c) 1994 Viccom */
	DRIVER( ssideki2 )	/* 0061 (c) 1994 SNK */
	DRIVER( spinmast )	/* 0062 (c) 1993 Data East Corporation */
	DRIVER( samsho2 )	/* 0063 (c) 1994 SNK */
	DRIVER( wh2j )		/* 0064 (c) 1994 ADK / SNK */
	DRIVER( wjammers )	/* 0065 (c) 1994 Data East Corporation */
	DRIVER( karnovr )	/* 0066 (c) 1994 Data East Corporation */
	DRIVER( gururin )	/* 0067 (c) 1994 Face */
	DRIVER( pspikes2 )	/* 0068 (c) 1994 Video System Co. */
	DRIVER( fatfury3 )	/* 0069 (c) 1995 SNK */
	DRIVER( zupapa )	/* 0070 Zupapa - released in 2001, 1994 prototype probably exists */
	DRIVER( b2b )       /* 0071 (c) 1994 Visco */
				/* 0072 Last Odyssey Pinball Fantasia (prototype) 1995 Monolith */
	DRIVER( panicbom )	/* 0073 (c) 1994 Eighting / Hudson */
	DRIVER( aodk )		/* 0074 (c) 1994 ADK / SNK */
	DRIVER( sonicwi2 )	/* 0075 (c) 1994 Video System Co. */
	DRIVER( zedblade )	/* 0076 (c) 1994 NMK */
				/* 0077 The Warlocks of the Fates (prototype) 1995 Astec */
	DRIVER( galaxyfg )	/* 0078 (c) 1995 Sunsoft */
	DRIVER( strhoop )	/* 0079 (c) 1994 Data East Corporation */
	DRIVER( quizkof )	/* 0080 (c) 1995 Saurus */
	DRIVER( ssideki3 )	/* 0081 (c) 1995 SNK */
	DRIVER( doubledr )	/* 0082 (c) 1995 Technos */
	DRIVER( pbobblen )	/* 0083 (c) 1994 Taito */
	DRIVER( pbobblenb )	/* 0083 (c) 1994 Taito */
	DRIVER( kof95 )		/* 0084 (c) 1995 SNK */
	DRIVER( kof95h )	/* 0084 (c) 1995 SNK */
				/* 0085 Shinsetsu Samurai Spirits Bushidoretsuden / Samurai Shodown RPG (CD only) */
	DRIVER( twsoc96 )	/* 0086 (c) 1996 Tecmo */
	DRIVER( samsho3 )	/* 0087 (c) 1995 SNK */
	DRIVER( samsho3h )	/* 0087 (c) 1995 SNK */
	DRIVER( fswords )	/* Korean hack of samsho3 */
	DRIVER( stakwin )	/* 0088 (c) 1995 Saurus */
	DRIVER( pulstar )	/* 0089 (c) 1995 Aicom */
	DRIVER( whp )		/* 0090 (c) 1995 ADK / SNK */
				/* 0091 */
	DRIVER( kabukikl )	/* 0092 (c) 1995 Hudson */
	DRIVER( neobombe )	/* 0093 (c) 1997 Hudson */
	DRIVER( gowcaizr )	/* 0094 (c) 1995 Technos */
	DRIVER( rbff1 )		/* 0095 (c) 1995 SNK */
	DRIVER( aof3 )		/* 0096 (c) 1996 SNK */
	DRIVER( aof3k )		/* Censored Korean release of rbff2 */
	DRIVER( sonicwi3 )	/* 0097 (c) 1995 Video System Co. */
				/* 0098 Idol Mahjong - final romance 2 (CD only? not confirmed, MVS might exist) */
				/* 0099 Neo Pool Masters */
	DRIVER( turfmast )	/* 0200 (c) 1996 Nazca */
	DRIVER( mslug )		/* 0201 (c) 1996 Nazca */
	DRIVER( puzzledp )	/* 0202 (c) 1995 Taito (Visco license) */
	DRIVER( moshougi )	/* 0203 (c) 1995 ADK / SNK */
				/* 0204 QP (prototype) */
				/* 0205 Neo-Geo CD Special (CD only) */
	DRIVER( marukodq )	/* 0206 (c) 1995 Takara */
	DRIVER( neomrdo )	/* 0207 (c) 1996 Visco */
	DRIVER( sdodgeb )	/* 0208 (c) 1996 Technos */
	DRIVER( goalx3 )	/* 0209 (c) 1995 Visco */
				/* 0210 Karate Ninja Sho (prototype) 1995 Yumekobo */
				/* 0211 Oshidashi Zintrick (CD only? not confirmed, MVS might exist) 1996 SNK/ADK */
	DRIVER( zintrckb )	/* 0211 hack - this is not a genuine MVS proto, its a bootleg made from the CD version */
	DRIVER( overtop )	/* 0212 (c) 1996 ADK */
	DRIVER( neodrift )	/* 0213 (c) 1996 Visco */
	DRIVER( kof96 )		/* 0214 (c) 1996 SNK */
	DRIVER( kof96h )	/* 0214 (c) 1996 SNK */
	DRIVER( ssideki4 )	/* 0215 (c) 1996 SNK */
	DRIVER( kizuna )	/* 0216 (c) 1996 SNK */
	DRIVER( ninjamas )	/* 0217 (c) 1996 ADK / SNK */
	DRIVER( ragnagrd )	/* 0218 (c) 1996 Saurus */
	DRIVER( pgoal )		/* 0219 (c) 1996 Saurus */
    DRIVER( ironclad )  /* 0220 (c) 1996 Saurus */
	DRIVER( magdrop2 )	/* 0221 (c) 1996 Data East Corporation */
	DRIVER( samsho4 )	/* 0222 (c) 1996 SNK */
	DRIVER( rbffspec )	/* 0223 (c) 1996 SNK */
	DRIVER( twinspri )	/* 0224 (c) 1996 ADK */
	DRIVER( wakuwak7 )	/* 0225 (c) 1996 Sunsoft */
				/* 0226 Pair Pair Wars (prototype) 1996 Sunsoft? */
	DRIVER( stakwin2 )	/* 0227 (c) 1996 Saurus */
	DRIVER( ghostlop )	/* 0228 GhostLop (prototype) 1996? Data East */
				/* 0229 King of Fighters '96 CD Collection (CD only) */
	DRIVER( breakers )	/* 0230 (c) 1996 Visco */
	DRIVER( miexchng )	/* 0231 (c) 1997 Face */
	DRIVER( kof97 )		/* 0232 (c) 1997 SNK */
	DRIVER( kof97h )	/* 0232 (c) 1997 SNK */
	DRIVER( kof97pls )	/* bootleg of kof97 */
	DRIVER( kog )		/* bootleg of kof97 */
	DRIVER( magdrop3 )	/* 0233 (c) 1997 Data East Corporation */
	DRIVER( lastblad )	/* 0234 (c) 1997 SNK */
	DRIVER( lastbladh )	/* 0234 (c) 1997 SNK */
	DRIVER( lastsold )	/* Censored Korean release of rbff2 */
	DRIVER( puzzldpr )	/* 0235 (c) 1997 Taito (Visco license) */
	DRIVER( irrmaze )	/* 0236 (c) 1997 SNK / Saurus */
	DRIVER( popbounc )	/* 0237 (c) 1997 Video System Co. */
	DRIVER( shocktro )	/* 0238 (c) 1997 Saurus */
	DRIVER( shocktroa )	/* 0238 (c) 1997 Saurus */
	DRIVER( blazstar )	/* 0239 (c) 1998 Yumekobo */
	DRIVER( rbff2 )		/* 0240 (c) 1998 SNK */
	DRIVER( rbff2h )	/* 0240 (c) 1998 SNK */
	DRIVER( rbff2k )	/* Censored Korean release of rbff2 */
	DRIVER( mslug2 )	/* 0241 (c) 1998 SNK */
	DRIVER( kof98 )		/* 0242 (c) 1998 SNK */
	DRIVER( kof98k )	/* 0242 (c) 1998 SNK */
	DRIVER( kof98h )	/* 0242 (c) 1998 SNK */
	DRIVER( lastbld2 )	/* 0243 (c) 1998 SNK */
	DRIVER( neocup98 )	/* 0244 (c) 1998 SNK */
	DRIVER( breakrev )	/* 0245 (c) 1998 Visco */
	DRIVER( shocktr2 )	/* 0246 (c) 1998 Saurus */
	DRIVER( lans2004 )	/* bootleg of shocktr2 */
	DRIVER( flipshot )	/* 0247 (c) 1998 Visco */
	DRIVER( pbobbl2n )	/* 0248 (c) 1999 Taito (SNK license) */
	DRIVER( ctomaday )	/* 0249 (c) 1999 Visco */
	DRIVER( mslugx )	/* 0250 (c) 1999 SNK */
	DRIVER( kof99 )		/* 0251 (c) 1999 SNK */
	DRIVER( kof99h )	/* 0251 (c) 1999 SNK */
	DRIVER( kof99e )	/* 0251 (c) 1999 SNK */
	DRIVER( kof99ka )	/* 0251 (c) 1999 SNK */
	DRIVER( kof99p )	/* 0251 (c) 1999 SNK */
	DRIVER( ganryu )	/* 0252 (c) 1999 Visco */
	DRIVER( garou )		/* 0253 (c) 1999 SNK */
	DRIVER( garouh )	/* 0253 (c) 1999 SNK */
	DRIVER( garoup )	/* 0253 (c) 1999 SNK */
	DRIVER( s1945p )	/* 0254 (c) 1999 Psikyo */
	DRIVER( preisle2 )	/* 0255 (c) 1999 Yumekobo */
	DRIVER( mslug3 )	/* 0256 (c) 2000 SNK */
	DRIVER( mslug3h )	/* 0256 (c) 2000 SNK */
	DRIVER( mslug3b6 )	/* bootleg */
	DRIVER( kof2000 )	/* 0257 (c) 2000 SNK */
	DRIVER( kof2000n )	/* 0257 (c) 2000 SNK */
				/* 0258 SNK vs. Capcom? */
	DRIVER( bangbead )	/* 0259 (c) 2000 Visco */
	DRIVER( nitd )		/* 0260 (c) 2000 Eleven / Gavaking */
	DRIVER( sengoku3 )	/* 0261 (c) 2001 SNK */
	DRIVER( kof2001 )	/* 0262 (c) 2001 Eolith / SNK */
	DRIVER( kof2001h )	/* 0262 (c) 2001 Eolith / SNK */
	DRIVER( cthd2003 )	/* bootleg of kof2001*/
	DRIVER( ct2k3sp )	/* bootleg of kof2001 */
	DRIVER( mslug4 )	/* 0263 (c) 2002 Mega Enterprise */
	DRIVER( ms4plus )	/* 0263 bootleg */
	DRIVER( rotd )		/* 0264 (c) 2002 Evoga */
	DRIVER( kof2002 )	/* 0265 (c) 2002 Eolith / Playmore */
	DRIVER( kf2k2pls )	/* bootleg */
	DRIVER( kf2k2pla )	/* bootleg */
	DRIVER( kf2k2mp )	/* bootleg */
	DRIVER( kf2k2mp2 )	/* bootleg */
	DRIVER( kof10th )	/* bootleg of kof2002 */
	DRIVER( kf2k5uni )	/* bootleg of kof2002 */
	DRIVER( kf10thep )	/* bootleg of kof2002 */
	DRIVER( kof2k4se )	/* bootleg of kof2002 */
	DRIVER( matrim )	/* 0266 (c) 2002 Atlus */
	DRIVER( pnyaa )		/* 0267 (c) 2003 Aiky / Taito */
	DRIVER( mslug5 )	/* 0268 (c) 2003 Playmore */
	DRIVER( ms5pcb )	/* 0268 (c) 2003 Playmore */
	DRIVER( ms5plus )	/* bootleg */
	DRIVER( ms5sp )
	DRIVER( svcpcb )	/* 0269 (c) 2003 Playmore / Capcom - JAMMA PCB */
	DRIVER( svcpcba )	/* 0269 (c) 2003 Playmore / Capcom - JAMMA PCB */
	DRIVER( svc )		/* 0269 (c) 2003 Playmore / Capcom */
	DRIVER( svcboot )	/* bootleg */
	DRIVER( svcplus )	/* bootleg */
	DRIVER( svcplusa )	/* bootleg */
	DRIVER( svcsplus )	/* bootleg */
	DRIVER( samsho5 )	/* 0270 (c) 2003 Playmore */
	DRIVER( samsho5h )	/* 0270 (c) 2003 Playmore */
	DRIVER( samsho5b )	/* bootleg */
	DRIVER( kf2k3pcb )	/* 0271 (c) 2003 Playmore - JAMMA PCB */
	DRIVER( kof2003 )	/* 0271 (c) 2003 Playmore */
	DRIVER( kf2k3bl )	/* bootleg */
	DRIVER( kf2k3bla )	/* bootleg */
	DRIVER( kf2k3pl )	/* bootleg */
	DRIVER( kf2k3upl )	/* bootleg */
	DRIVER( samsh5sp )	/* 0272 (c) 2003 Playmore */
	DRIVER( samsh5spho )	/* 0272 (c) 2003 Playmore */
	DRIVER( samsh5sph )	/* 0272 (c) 2003 Playmore */

	DRIVER( diggerma )
	DRIVER( lasthope )
	DRIVER( knightsc )
	DRIVER( xenocris )
	DRIVER( hypernoi )
	DRIVER( cyborg )
	DRIVER( cbarrel )
	DRIVER( gladmort )
    DRIVER( doubled1 )  /* (c) 2025 La Casa De Ruivo / Neo Byte Force */
	DRIVER( 19yy )
	DRIVER( bpanicdx )
	DRIVER( columnsn )
	DRIVER( columnsncd )
	DRIVER( totc )
	DRIVER( teot )
	DRIVER( flapchck )
	DRIVER( ffeast )
	DRIVER( karnovn )
	DRIVER( looptris )
	DRIVER( looptrsp )
	DRIVER( neopang )
	DRIVER( neopong )
	DRIVER( ngtetris )
	DRIVER( nsmb )
	DRIVER( timesup )
	DRIVER( cnbe2018 )
	DRIVER( caravan )
	DRIVER( fixfelng )
	DRIVER( wrldracr )
	DRIVER( yoyoshkn )
	DRIVER( abyssal )
	DRIVER( neo2048 )
	DRIVER( violentv )
	DRIVER( blueandr )
	DRIVER( 1stdef )
	DRIVER( arena2 )
	DRIVER( 7wonders )
	DRIVER( maiya )
	DRIVER( maiyaluna )
	DRIVER( centuryxi )
	DRIVER( nosignal )
	DRIVER( warriorm )
	DRIVER( shadowlf )
	DRIVER( seraph )
	DRIVER( veilriot )
	DRIVER( mslug5ast )

	/* The BreezaSoft games don't have proper ID codes */
	DRIVER( jockeygp )

	/* Alpha Denshi games */
	DRIVER( shougi )
	DRIVER( shougi2 )
	DRIVER( champbas )	/* (c) 1983 Sega */
	DRIVER( champbasj )	/* (c) 1983 Alpha Denshi Co. */
	DRIVER( champbasja )	/* (c) 1983 Alpha Denshi Co. */
	DRIVER( champbb2 )	/* (c) 1983 Sega */
	DRIVER( tbasebal )	/* (c) 1983 ? */
	DRIVER( exctsccr )	/* (c) 1983 Alpha Denshi Co. */
	DRIVER( exctsccra )	/* (c) 1983 Alpha Denshi Co. */
	DRIVER( exctsccrb )	/* bootleg */
	DRIVER( exctscc2 )	/* (c) 1984 Alpha Denshi Co. */
	DRIVER( talbot )	/* Volt Electronics */
	DRIVER( equites )	/* (c) 1984 Alpha Denshi Co. */
	DRIVER( equitess )	/* (c) 1984 Alpha Denshi Co./Sega */
	DRIVER( gekisou )	/* (c) 1985 Eastern */
	DRIVER( bullfgtr )	/* (c) 1984 Alpha Denshi Co. */
	DRIVER( bullfgtrs )	/* (c) 1984 Alpha Denshi Co./Sega */
	DRIVER( kouyakyu )	/* (c) 1985 Alpha Denshi Co. */
	DRIVER( splndrbt )	/* (c) 1985 Alpha Denshi Co. */
	DRIVER( splndrbt2 )	/* (c) 1985 Alpha Denshi Co. */
	DRIVER( hvoltage )	/* (c) 1985 Alpha Denshi Co. */

	/* SNK / Alpha 68K games */
	DRIVER( sstingry )	/* (c) 1986 Alpha Denshi Co. */
	DRIVER( kyros )		/* (c) 1987 World Games */
	DRIVER( kyrosj )	/* (c) 1986 Alpha Denshi Co. */
	DRIVER( jongbou )	/* (c) 1987 SNK */
	DRIVER( jongbou2 )	/* (c) 1987 SNK */
	DRIVER( paddlema )	/* Alpha-68K96I  'PM' (c) 1988 SNK */
	DRIVER( timesold )	/* Alpha-68K96II 'BT' (c) 1987 SNK / Romstar */
	DRIVER( timesold1 )	/* Alpha-68K96II 'BT' (c) 1987 */
	DRIVER( btlfield )	/* Alpha-68K96II 'BT' (c) 1987 */
	DRIVER( btlfieldb )	/* bootleg */
	DRIVER( skysoldr )	/* Alpha-68K96II 'SS' (c) 1988 SNK (Romstar with dip switch) */
	DRIVER( goldmedl )	/* Alpha-68K96II 'GM' (c) 1988 SNK */
	DRIVER( goldmedla )	/* Alpha-68K96II 'GM' (c) 1988 SNK */
	DRIVER( goldmedlb )	/* Alpha-68K96II bootleg */
	DRIVER( skyadvnt )	/* Alpha-68K96V  'SA' (c) 1989 Alpha Denshi Co. */
	DRIVER( skyadvntu )	/* Alpha-68K96V  'SA' (c) 1989 SNK of America licensed from Alpha */
	DRIVER( skyadvntj )	/* Alpha-68K96V  'SA' (c) 1989 Alpha Denshi Co. */
	DRIVER( gangwars )	/* Alpha-68K96V       (c) 1989 Alpha Denshi Co. */
	DRIVER( gangwarsu )	/* Alpha-68K96V       (c) 1989 Alpha Denshi Co. */
	DRIVER( gangwarsb )	/* Alpha-68K96V bootleg */
	DRIVER( sbasebal )	/* Alpha-68K96V       (c) 1989 SNK of America licensed from Alpha */
	DRIVER( tnextspc )	/* A8003 'NS' (c) 1989 */

	DRIVER( meijinsn )

	/* Technos games */
	DRIVER( scregg )	/* TA-0001 (c) 1983 */
	DRIVER( eggs )		/* TA-0002 (c) 1983 Universal USA */
	DRIVER( dommy )		/* TA-00?? (c) */
	DRIVER( bigprowr )	/* TA-0007 (c) 1983 */
	DRIVER( tagteam )	/* TA-0007 (c) 1983 + Data East license */
	DRIVER( ssozumo )	/* TA-0008 (c) 1984 */
	DRIVER( mystston )	/* TA-0010 (c) 1984 */
	DRIVER( myststono )	/* TA-0010 (c) 1984 */
	DRIVER( dogfgt )	/* TA-0011 (c) 1984 */
	DRIVER( dogfgtj )	/* TA-0011 (c) 1984 */
	DRIVER( bogeyman )	/* -0204-0 (Data East part number) (c) [1985?] */
	DRIVER( matmania )	/* TA-0015 (c) 1985 + Taito America license */
	DRIVER( excthour )	/* TA-0015 (c) 1985 + Taito license */
	DRIVER( maniach )	/* TA-0017 (c) 1986 + Taito America license */
	DRIVER( maniach2 )	/* TA-0017 (c) 1986 + Taito America license */
	DRIVER( renegade )	/* TA-0018 (c) 1986 + Taito America license */
	DRIVER( renegadeb )	/* bootleg */
	DRIVER( kuniokun )	/* TA-0018 (c) 1986 */
	DRIVER( kuniokunb )	/* bootleg */
	DRIVER( xsleena )	/* TA-0019 (c) 1986 */
	DRIVER( xsleenaj )	/* TA-0019 (c) 1986 */
	DRIVER( xsleenab )	/* bootleg */
	DRIVER( solrwarr )	/* TA-0019 (c) 1986 Taito + Memetron license */
	DRIVER( battlane )	/* -0215, -0216 (Data East part number) (c) 1986 + Taito license */
	DRIVER( battlane2 )	/* -0215, -0216 (Data East part number) (c) 1986 + Taito license */
	DRIVER( battlane3 )	/* -0215, -0216 (Data East part number) (c) 1986 + Taito license */
	DRIVER( ddragon )	/* TA-0021 (c) 1987 */
	DRIVER( ddragonj )	/* TA-0021 (c) 1987 */
	DRIVER( ddragonu )	/* TA-0021 (c) 1987 Taito America */
	DRIVER( ddragona )	/* TA-0021 (c) 1987 Taito */
	DRIVER( ddragonbl )	/* bootleg */
	DRIVER( spdodgeb )	/* TA-0022 (c) 1987 */
	DRIVER( nkdodgeb )	/* TA-0022 (c) 1987 (Japan) */
	DRIVER( chinagat )	/* TA-0023 (c) 1988 Taito + Romstar license (US) */
	DRIVER( saiyugou )	/* TA-0023 (c) 1988 (Japan) */
	DRIVER( saiyugoub1 )	/* bootleg */
	DRIVER( saiyugoub2 )	/* bootleg */
	DRIVER( wwfsstar )	/* TA-0024 (c) 1989 (Europe) */
	DRIVER( wwfsstaru7 )	/* TA-0024 (c) 1989 (US revision 7) */
	DRIVER( wwfsstaru6 )	/* TA-0024 (c) 1989 (US revision 6) */
	DRIVER( wwfsstaru4 )	/* TA-0024 (c) 1989 (US revision 4) */
	DRIVER( wwfsstarj )	/* TA-0024 (c) 1989 (Japan) */
	DRIVER( wwfsstarc )	/* TA-0024 (c) 1989 (Canada) */
	DRIVER( wwfsstarb )	/* bootleg */
	DRIVER( wwfsstarb2 )	/* bootleg */
	DRIVER( vball )		/* TA-0025 (c) 1988 */
	DRIVER( vballb )	/* TA-0025 (c) 1988 */
	DRIVER( vball2pj )	/* TA-0025 (c) 1988 (Japan) */
	DRIVER( ddragon2 )	/* TA-0026 (c) 1988 (World) */
	DRIVER( ddragon2u )	/* TA-0026 (c) 1988 (US) */
	DRIVER( ddragon2fac )	/* hack */
	DRIVER( toffy )		/* (c) 1993 Midas */
	DRIVER( stoffy )	/* (c) 1994 Midas + Unico */
	DRIVER( stoffyu )	/* (c) 1994 Midas + Unico */
	DRIVER( ddungeon )	/* Game Room */
	DRIVER( ddungeone )	/* Game Room */
	DRIVER( darktowr )	/* Game Room */
	DRIVER( tstrike )	/* Game Room */
	DRIVER( tstrikea )	/* Game Room */
	DRIVER( ctribe )	/* TA-0028 (c) 1990 (US) */
	DRIVER( ctribeb )	/* bootleg */
	DRIVER( blockout )	/* TA-0029 (c) 1989 + California Dreams */
	DRIVER( blockout2 )	/* TA-0029 (c) 1989 + California Dreams */
	DRIVER( blockoutj )	/* TA-0029 (c) 1989 + California Dreams (Japan) */
	DRIVER( agress )	/* TA-0029 (c) 1991 Palco */
	DRIVER( agressb )	/* TA-0029 (c) 1991 Palco */
	DRIVER( ddragon3 )	/* TA-0030 (c) 1990 (US) */
	DRIVER( ddragon3j )	/* TA-0030 (c) 1990 (Japan) */
	DRIVER( ddragon3b )	/* bootleg */
	DRIVER( wwfwfest )	/* TA-0031 (c) 1991 (US) */
	DRIVER( wwfwfestu )	/* TA-0031 (c) 1991 (US) */
	DRIVER( wwfwfestub )	/* bootleg */
	DRIVER( wwfwfestj )	/* TA-0031 (c) 1991 (Japan) */
	DRIVER( shadfrce )	/* TA-0032 (c) 1993 (US) */
	DRIVER( shadfrceu )	/* TA-0032 (c) 1993 (US) */

	/* Stern "Berzerk hardware" games */
	DRIVER( berzerk )	/* (c) 1980 */
	DRIVER( berzerka )	/* (c) 1980 */
	DRIVER( berzerkb )	/* (c) 1980 */
	DRIVER( frenzy )	/* (c) 1982 */
	DRIVER( moonwarp )

	/* Stern 'Mazer Blazer hardware' games */
	DRIVER( mazerbla )
	DRIVER( mazerblaa )
	DRIVER( greatgun )

	/* Other Stern */
	DRIVER( supdrapo )

	/* GamePlan games */
	DRIVER( toratora )	/* (c) 1980 Game Plan */
	DRIVER( megatack )	/* (c) 1980 Centuri */
	DRIVER( killcom )	/* (c) 1980 Centuri */
	DRIVER( challeng )	/* (c) 1981 Centuri */
	DRIVER( kaos )		/* (c) 1981 */

	/* Zaccaria games */
	DRIVER( sia2650 )	/* (c) 1978 */
	DRIVER( tinv2650 )	/* (c) 1978 */
	DRIVER( dodgem )	/* (c) 1979 */
	DRIVER( galaxia )	/* (c) 1979 */
	DRIVER( astrowar )	/* (c) 1980 Zaccaria / Zelco */
	DRIVER( laserbat )	/* (c) 1981 */
	DRIVER( lazarian )	/* (c) 1981 */
	DRIVER( catnmous )	/* (c) 1982 */
	DRIVER( catnmousa )	/* (c) 1982 */
	DRIVER( monymony )	/* (c) 1983 */
	DRIVER( jackrabt )	/* (c) 1984 */
	DRIVER( jackrabt2 )	/* (c) 1984 */
	DRIVER( jackrabts )	/* (c) 1984 */

	/* UPL games */
	DRIVER( mouser )	/* UPL-83001 (c) 1983 */
	DRIVER( mouserc )	/* UPL-83001 (c) 1983 */
	DRIVER( nova2001 )	/* UPL-83005 (c) 1983 */
	DRIVER( nova2001u )	/* UPL-83005 (c) [1983] + Universal license */
	DRIVER( ninjakun )	/* UPL-84003 (c) 1984 Taito Corporation */
	DRIVER( raiders5 )	/* UPL-85004 (c) 1985 */
	DRIVER( raiders5t )
	DRIVER( pkunwar )	/* UPL-????? [1985?] */
	DRIVER( pkunwarj )	/* UPL-????? [1985?] */
	DRIVER( xxmissio )	/* UPL-86001 [1986] */
	DRIVER( ninjakd2 )	/* UPL-????? (c) 1987 */
	DRIVER( ninjakd2a )	/* UPL-????? (c) 1987 */
	DRIVER( ninjakd2b )	/* UPL-????? (c) 1987 */
	DRIVER( rdaction )	/* UPL-87003?(c) 1987 + World Games license */
	DRIVER( mnight )	/* UPL-????? (c) 1987 distributed by Kawakus */
	DRIVER( mnightj )	/* UPL-????? (c) 1987 distributed by Kawakus */
	DRIVER( arkarea )	/* UPL-87007 (c) [1988?] */
	DRIVER( robokid )	/* UPL-88013 (c) 1988 */
	DRIVER( robokidj )	/* UPL-88013 (c) 1988 */
	DRIVER( robokidj2 )	/* UPL-88013 (c) 1988 */
	DRIVER( omegaf )	/* UPL-89016 (c) 1989 */
	DRIVER( omegafs )	/* UPL-89016 (c) 1989 */

	/* UPL/NMK/Banpresto games */
	DRIVER( urashima )	/* UPL-89052 */
	DRIVER( tharrier )	/* UPL-89053 (c) 1989 UPL + American Sammy license */
	DRIVER( tharrieru )	/* UPL-89053 (c) 1989 UPL + American Sammy license */
	DRIVER( mustang )	/* UPL-90058 (c) 1990 UPL */
	DRIVER( mustangs )	/* UPL-90058 (c) 1990 UPL + Seoul Trading */
	DRIVER( mustangb )	/* bootleg */
	DRIVER( bioship )	/* UPL-90062 (c) 1990 UPL + American Sammy license */
	DRIVER( vandyke )	/* UPL-90064 (c) UPL */
	DRIVER( vandykejal )	/* UPL-90064 (c) Jaleco */
	DRIVER( vandykejal2 )	/* UPL-90064 (c) Jaleco */
	DRIVER( blkheart )	/* UPL-91069 */
	DRIVER( blkheartj )	/* UPL-91069 */
	DRIVER( acrobatm )	/* UPL-91073 (c) 1991 UPL + Taito license */
	DRIVER( strahl )	/* UPL-91074 (c) 1992 UPL (Japan) */
	DRIVER( strahlj )	/* UPL-91074 (c) 1992 UPL (Japan) */
	DRIVER( strahlja )	/* UPL-91074 (c) 1992 UPL (Japan) */
	DRIVER( bjtwin )	/* UPL-93087 (c) 1993 NMK */
	DRIVER( tdragon2 )	/* UPL-93091 (c) 1993 NMK */
	DRIVER( tdragon2a )	/* UPL-93091 (c) 1993 NMK */
	DRIVER( bigbang )	/* UPL-93091 (c) 1993 NMK */
	DRIVER( tdragon )	/* (c) 1991 NMK / Tecmo */
	DRIVER( tdragonb )	/* bootleg */
	DRIVER( hachamf )	/* (c) 1991 NMK */
	DRIVER( ddealer )	/* (c) 1991 NMK */
        DRIVER( hachamfb )	/* bootleg */
	DRIVER( macross )	/* (c) 1992 Banpresto */
	DRIVER( riot )		/* (c) 1992 NMK */
	DRIVER( gunnail )	/* (c) 1993 NMK / Tecmo */
	DRIVER( macross2 )	/* (c) 1993 Banpresto */
	DRIVER( sabotenb )	/* (c) 1992 NMK / Tecmo */
	DRIVER( sabotenba )	/* (c) 1992 NMK / Tecmo */
	DRIVER( tomagic )
	DRIVER( dolmen )
	DRIVER( nouryoku )	/* (c) 1995 Tecmo */
	DRIVER( manybloc )	/* (c) 1991 Bee-Oh */
	DRIVER( ssmissin )	/* (c) 1992 Comad */
	DRIVER( airattck )	/* (c) 1996 Comad */
	DRIVER( arcadian )	/* (c) 1994 Media Trading Corp */
	DRIVER( rapheroa )	/* (c) 1994 Media Trading Corp */

	/* Jaleco Mahjong Games, Similar Hardware to the NMK ones above? */
	DRIVER( daireika )
	DRIVER( mjzoomin )
	DRIVER( kakumei )
	DRIVER( kakumei2 )
	DRIVER( suchiesp )

	/* Based on nmk16? */
	DRIVER( quizpani )
	DRIVER( acommand )

	/* don't know what hardare Banpresto used for these games */
	DRIVER( macrossp )	/* (c) 1996 Banpresto */
	DRIVER( quizmoon )	/* (c) 1997 Banpresto */

	/* Face/NMK games */
	DRIVER( gakupara )	/* (c) 1991 NMK */
	DRIVER( quizdna )	/* (c) 1992 Face */
	DRIVER( gekiretu )	/* (c) 1992 Face */

	/* Williams/Midway games */
	DRIVER( narc )		/* (c) 1988 Williams */
	DRIVER( narc3 )		/* (c) 1988 Williams */
	DRIVER( trog )		/* (c) 1990 Midway */
	DRIVER( trog4 )		/* (c) 1990 Midway */
	DRIVER( trog3 )		/* (c) 1990 Midway */
	DRIVER( trogpa6 )	/* (c) 1990 Midway */
	DRIVER( trogpa4 )	/* (c) 1990 Midway */
	DRIVER( smashtv )	/* (c) 1990 Williams */
	DRIVER( smashtv6 )	/* (c) 1990 Williams */
	DRIVER( smashtv5 )	/* (c) 1990 Williams */
	DRIVER( smashtv4 )	/* (c) 1990 Williams */
	DRIVER( hiimpact )	/* (c) 1990 Williams */
	DRIVER( hiimpact4 )	/* (c) 1990 Williams */
	DRIVER( hiimpact3 )	/* (c) 1990 Williams */
	DRIVER( hiimpactp )	/* (c) 1990 Williams */
	DRIVER( shimpact )	/* (c) 1991 Midway */
	DRIVER( shimpactl1 )	/* (c) 1991 Midway */
	DRIVER( shimpactp5 )	/* (c) 1991 Midway */
	DRIVER( strkforc )	/* (c) 1991 Midway */
	DRIVER( saurnfrnt )	/* (c) 1991 Williams */
	DRIVER( mk )		/* (c) 1992 Midway */
	DRIVER( mkr4 )		/* (c) 1992 Midway */
	DRIVER( mkprot9 )	/* (c) 1992 Midway */
	DRIVER( mkla1 )		/* (c) 1992 Midway */
	DRIVER( mkla2 )		/* (c) 1992 Midway */
	DRIVER( mkla3 )		/* (c) 1992 Midway */
	DRIVER( mkla4 )		/* (c) 1992 Midway */
	DRIVER( mkyawdim )
	DRIVER( term2 )		/* (c) 1992 Midway */
	DRIVER( term2la3 )	/* (c) 1992 Midway */
	DRIVER( term2la2 )	/* (c) 1992 Midway */
	DRIVER( term2la1 )	/* (c) 1992 Midway */
	DRIVER( totcarn )	/* (c) 1992 Midway */
	DRIVER( totcarnp1 )	/* (c) 1992 Midway */
	DRIVER( mk2 )		/* (c) 1993 Midway */
	DRIVER( mk2r32e )	/* (c) 1993 Midway */
	DRIVER( mk2r21 )	/* (c) 1993 Midway */
	DRIVER( mk2r14 )	/* (c) 1993 Midway */
	DRIVER( mk2r42 )	/* hack */
	DRIVER( mk2r91 )	/* hack */
	DRIVER( mk2chal )	/* hack */
	DRIVER( jdreddp )	/* (c) 1993 Midway */
	DRIVER( nbajam )	/* (c) 1993 Midway */
	DRIVER( nbajamr2 )	/* (c) 1993 Midway */
	DRIVER( nbajamte )	/* (c) 1994 Midway */
	DRIVER( nbajamte1 )	/* (c) 1994 Midway */
	DRIVER( nbajamte2a )	/* (c) 1994 Midway */
	DRIVER( nbajamte3 )	/* (c) 1994 Midway */
	DRIVER( mk07 )
	DRIVER( mk2s03 )
	DRIVER( umk2s01 )
	DRIVER( nbajam03 )
	DRIVER( nbajam04 )
	DRIVER( revx )		/* (c) 1994 Midway */
	DRIVER( revx1 )		/* (c) 1994 Midway */
	DRIVER( mk3 )		/* (c) 1994 Midway */
	DRIVER( mk3r20 )	/* (c) 1994 Midway */
	DRIVER( mk3r10 )	/* (c) 1994 Midway */
	DRIVER( umk3 )		/* (c) 1994 Midway */
	DRIVER( umk3r11 )	/* (c) 1994 Midway */
	DRIVER( umk3r10 )	/* (c) 1994 Midway */
	DRIVER( umk3plus20220307 )
	DRIVER( wwfmania )	/* (c) 1995 Midway */
	DRIVER( openice )	/* (c) 1995 Midway */
	DRIVER( nbahangt )	/* (c) 1996 Midway */
	DRIVER( nbahangtl11 )	/* (c) 1996 Midway */
	DRIVER( nbamht )	/* (c) 1996 Midway */
	DRIVER( nbamhtl10 )	/* (c) 1996 Midway */
	DRIVER( rmpgwt )	/* (c) 1997 Midway */
	DRIVER( rmpgwt11 )	/* (c) 1997 Midway */
	DRIVER( crusnusa )	/* (c) 1994 Midway */
	DRIVER( crusnusa41 )	/* (c) 1994 Midway */
	DRIVER( crusnusa40 )	/* (c) 1994 Midway */
	DRIVER( crusnusa21 )	/* (c) 1994 Midway */
	DRIVER( crusnwld )	/* (c) 1996 Midway */
	DRIVER( crusnwld23 )	/* (c) 1996 Midway */
	DRIVER( crusnwld20 )	/* (c) 1996 Midway */
	DRIVER( crusnwld13 )	/* (c) 1996 Midway */
	DRIVER( offroadc )	/* (c) 1997 Midway */
	DRIVER( offroadc1 )	/* (c) 1997 Midway */
	DRIVER( wargods )	/* (c) 1996 Midway */
	DRIVER( mk4 )		/* (c) 1997 Midway */
	DRIVER( invasnab )	/* (c) 1999 Midway */
	DRIVER( invasnab4 )	/* (c) 1999 Midway */
	DRIVER( crusnexo )	/* (c) 1999 Midway */
	DRIVER( crusnexob )	/* (c) 1999 Midway */
	DRIVER( thegrid )	/* (c) 2000 Midway */

	/* Midway / Atari  Voodoo based Hardware (Seattle, Flagstaff) */
	DRIVER( wg3dh )		/* (c) 1996 Atari Games */
	DRIVER( mace )		/* (c) 1996 Atari Games */
	DRIVER( macea )		/* (c) 1996 Atari Games */
	DRIVER( sfrush )	/* (c) 1996 Atari Games */
	DRIVER( sfrushrk )	/* (c) 1996 Atari Games */
	DRIVER( calspeed )	/* (c) 1996 Atari Games */
	DRIVER( calspeedb )	/* (c) 1996 Atari Games */
	DRIVER( vaportrx )	/* (c) 1998 Atari Games */
	DRIVER( vaportrxp )	/* (c) 1998 Atari Games */
	DRIVER( carnevil )	/* (c) 1998 Midway Games */
	DRIVER( biofreak )	/* (c) 1997 Midway Games (prototype) */
	DRIVER( blitz )		/* (c) 1997 Midway Games */
	DRIVER( blitz99 )	/* (c) 1998 Midway Games */
	DRIVER( blitz2k )	/* (c) 1999 Midway Games */
	DRIVER( hyprdriv )	/* (c) 1998 Midway Games */

	/* Midway / Atari  Voodoo 2 & 3 - based Hardware (Vegas, Denver, Durango) */
	DRIVER( gauntleg )	/* (c) 1998 Atari Games */
	DRIVER( gauntleg12 )	/* (c) 1998 Atari Games */
	DRIVER( tenthdeg )	/* (c) 1998 Atari Games (prototype) */
	DRIVER( roadburn )	/* (c) 1999 Atari Games */
	DRIVER( roadburn1 )
	DRIVER( sf2049 )	/* (c) 1999 Atari Games */
	DRIVER( sf2049se )	/* (c) 1999 Atari Games */
	DRIVER( sf2049te )	/* (c) 1999 Atari Games */
	DRIVER( warfa )		/* (c) 1999 Atari Games */
	DRIVER( nbashowt )	/* (c) 1998 Midway Games */
	DRIVER( nbanfl )	/* (c) 1999 Midway Games */
	DRIVER( nbagold )
	DRIVER( gauntdl )	/* (c) 1999 Midway Games */
	DRIVER( gauntdl24 )	/* (c) 1999 Midway Games */
	DRIVER( cartfury )	/* (c) 2000 Midway Games */

	/* Cinematronics raster games */
	DRIVER( embargo )
	DRIVER( tripool )	/* (c) 1981 Noma (Casino Tech license) */
	DRIVER( tripoola )	/* (c) 1981 Noma (Costal Games license) */
	DRIVER( joinem )	/* (c) 1986 Global */
	DRIVER( unclepoo )	/* (c) 1983 Diatec */
	DRIVER( loverboy )	/* (c) 1983 G.T Enterprise Inc */
	DRIVER( striv )		/* (c) 1985 Hara Industries */
	DRIVER( strivf )	/* (c) 1985 Hara Industries */
	DRIVER( jack )		/* (c) 1982 Cinematronics */
	DRIVER( jack2 )		/* (c) 1982 Cinematronics */
	DRIVER( jack3 )		/* (c) 1982 Cinematronics */
	DRIVER( treahunt )	/* (c) 1982 Hara Ind. */
	DRIVER( zzyzzyxx )	/* (c) 1982 Cinematronics + Advanced Microcomputer Systems */
	DRIVER( zzyzzyxx2 )	/* (c) 1982 Cinematronics + Advanced Microcomputer Systems */
	DRIVER( brix )		/* (c) 1982 Cinematronics + Advanced Microcomputer Systems */
	DRIVER( freeze )	/* Cinematronics */
	DRIVER( sucasino )	/* (c) 1982 Data Amusement */

	/* Cinematronics vector games */
	DRIVER( spacewar )
	DRIVER( barrier )
	DRIVER( starcas )	/* (c) 1980 */
	DRIVER( starcas1 )	/* (c) 1980 */
	DRIVER( starcasp )
	DRIVER( starcase )
	DRIVER( stellcas )
	DRIVER( spaceftr )
	DRIVER( tailg )
	DRIVER( ripoff )
	DRIVER( armora )
	DRIVER( armorap )
	DRIVER( armorar )
	DRIVER( wotw )
	DRIVER( wotwc )
	DRIVER( warrior )
	DRIVER( starhawk )
	DRIVER( solarq )	/* (c) 1981 */
	DRIVER( boxingb )	/* (c) 1981 */
	DRIVER( speedfrk )
	DRIVER( sundance )
	DRIVER( demon )		/* (c) 1982 Rock-ola */
	DRIVER( qb3 )
	/* this one uses 68000+Z80 instead of the Cinematronics CPU */
	DRIVER( cchasm )
	DRIVER( cchasm1 )	/* (c) 1983 Cinematronics / GCE */

	/* "The Pit hardware" games */
	DRIVER( roundup )	/* (c) 1981 Amenip/Centuri */
	DRIVER( fitter )	/* (c) 1981 Taito */
	DRIVER( thepit )	/* (c) 1982 Taito */
	DRIVER( thepitj )	/* (c) 1982 Taito */
	DRIVER( thepitu1 )	/* (c) 1982 Centuri */
	DRIVER( dockman )	/* (c) 1982 Taito Corp. */
	DRIVER( portman )	/* (c) 1982 Nova Games Ltd. */
	DRIVER( funnymou )	/* (c) 1982 Chuo Co. Ltd */
	DRIVER( suprmous )	/* (c) 1982 Taito */
	DRIVER( machomou )	/* (c) 1982 Techstar */
	DRIVER( desertdn )	/* (c) 1982 Kawakusu (Video Optics license) */
	DRIVER( intrepid )	/* (c) 1983 Nova Games Ltd. */
	DRIVER( intrepid2 )	/* (c) 1983 Nova Games Ltd. */
	DRIVER( zaryavos )	/* (c) 1983 Nova Games of Canada (prototype) */
	DRIVER( timelimt )	/* (c) 1983 Chuo Co. Ltd */
	DRIVER( progress )	/* (c) 1984 Chuo Co. Ltd */
	DRIVER( rtriv )		/* (c) 198? Romar */

	/* Valadon Automation games */
	DRIVER( bagman )	/* (c) 1982 */
	DRIVER( bagnard )	/* (c) 1982 */
	DRIVER( bagnarda )	/* (c) 1982 */
	DRIVER( bagmans )	/* (c) 1982 + Stern license */
	DRIVER( bagmans4 )	/* (c) 1982 + Stern license */
	DRIVER( sbagman )	/* (c) 1984 */
	DRIVER( sbagman2 )	/* (c) 1984 */
	DRIVER( sbagmans )	/* (c) 1984 + Stern license */
	DRIVER( pickin )	/* (c) 1983 */
	DRIVER( botanic )	/* (c) 1985 */
	DRIVER( botanicf )	/* (c) 1985 */
	DRIVER( squaitsa )	/* (c) 1984 Itisa */
	DRIVER( tankbust )	/* (c) 1985 */

	/* Seibu Denshi / Seibu Kaihatsu games */
	DRIVER( stinger )	/* (c) 1983 Seibu Denshi */
	DRIVER( stinger2 )	/* (c) 1983 Seibu Denshi */
	DRIVER( scion )		/* (c) 1984 Seibu Denshi */
	DRIVER( scionc )	/* (c) 1984 Seibu Denshi + Cinematronics license */
	DRIVER( kungfut )	/* (c) 1984 Seibu Kaihatsu */
	DRIVER( kungfuta )	/* (c) 1984 Seibu Kaihatsu */
	DRIVER( wiz )		/* (c) 1985 Seibu Kaihatsu */
	DRIVER( wizt )		/* (c) 1985 Taito Corporation */
	DRIVER( kncljoe )	/* (c) 1985 Taito Corporation */
	DRIVER( kncljoea )	/* (c) 1985 Taito Corporation */
	DRIVER( bcrusher )	/* bootleg */
	DRIVER( empcity )	/* (c) 1986 Seibu Kaihatsu (bootleg?) */
	DRIVER( empcityu )	/* (c) 1986 Taito (Romstar License) */
	DRIVER( empcityj )	/* (c) 1986 Taito Corporation (Japan) */
	DRIVER( stfight )	/* (c) 1986 Seibu Kaihatsu (Germany) (bootleg?) */
	DRIVER( stfighta )	/* (c) 1986 Seibu Kaihatsu (bootleg?) */
	DRIVER( darkmist )	/* (c) 1986 Taito */
	DRIVER( mustache )	/* (c) 1987 March */
	DRIVER( cshootert )	/* (c) 1987 Taito */
	DRIVER( cshooter )	/* (c) 1987 JKH */
	DRIVER( airraid )	/* (c) 1987 Seibu Kaihatsu */
	DRIVER( failgate )	/* (c) 1991 Success */
	DRIVER( metlfrzr )	/* (c) 1989 Seibu Kaihatsu */
	DRIVER( panicr )	/* Seibu / Taito */
	DRIVER( deadang )	/* (c) 1988 Seibu Kaihatsu */
	DRIVER( ghunters )	/* (c) 1988 Seibu Kaihatsu + Segasa/Sonic license */
	DRIVER( dynduke )	/* (c) 1989 Seibu Kaihatsu + Fabtek license */
	DRIVER( dyndukej )	/* (c) 1989 Seibu Kaihatsu + Fabtek license */
	DRIVER( dyndukeu )	/* (c) 1989 Seibu Kaihatsu + Fabtek license */
	DRIVER( dbldynj )	/* (c) 1989 Seibu Kaihatsu + Fabtek license */
	DRIVER( dbldynu )	/* (c) 1989 Seibu Kaihatsu + Fabtek license */
	DRIVER( raiden )	/* (c) 1990 Seibu Kaihatsu */
	DRIVER( raidenb )	/* (c) 1990 Seibu Kaihatsu */
	DRIVER( raidenk )	/* (c) 1990 Seibu Kaihatsu + IBL Corporation license */
	DRIVER( raident )	/* (c) 1990 Seibu Kaihatsu + Liang HWA Electronics license */
	DRIVER( sdgndmps )	/* (c) Banpresto / Bandai (Japan) */
	DRIVER( dcon )		/* (c) 1992 Success */
	DRIVER( sengokmj )	/* (c) 1991 Sigma */


	DRIVER( raiden2 )
	DRIVER( raiden2u )
	DRIVER( raiden2hk )
	DRIVER( raiden2j )
	DRIVER( raiden2i )
	DRIVER( raiden2nl )
	DRIVER( raiden2e )
	DRIVER( raiden2ea )
	DRIVER( raiden2eu )
	DRIVER( raiden2eua )
	DRIVER( raiden2eg )
	DRIVER( raiden2dx )
	DRIVER( raidendx )
	DRIVER( raidendxa1 )
	DRIVER( raidendxa2 )
	DRIVER( raidendxk )
	DRIVER( raidendxu )
	DRIVER( raidendxg )
	DRIVER( raidendxnl )
	DRIVER( raidendxj )
	DRIVER( raidendxch )
	DRIVER( zeroteam )
	DRIVER( zeroteama )
	DRIVER( zeroteamb )
	DRIVER( nzeroteam )
	DRIVER( nzeroteamb )
	DRIVER( r2dx_v33 )
	DRIVER( r2dx_v33_r2 )
	DRIVER( zerotm2k )

	/* Seibu SPI System games */

	DRIVER( senkyu )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( senkyua )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( batlball )	/* (c) 1995 Seibu Kaihatsu (Tuning license) */
	DRIVER( batlballo )	/* (c) 1995 Seibu Kaihatsu (Tuning license) */
	DRIVER( batlballu )	/* (c) 1995 Seibu Kaihatsu (Fabtek license) */
	DRIVER( batlballa )	/* (c) 1995 Seibu Kaihatsu (Metrotainment license) */
	DRIVER( batlballe )	/* (c) 1995 Seibu Kaihatsu (Metrotainment license) */
	DRIVER( batlballpt )	/* (c) 1995 Seibu Kaihatsu */

	DRIVER( viprp1 )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( viprp1k )	/* (c) 1995 Seibu Kaihatsu (Dream Island license) */
	DRIVER( viprp1u )	/* (c) 1995 Seibu Kaihatsu (Fabtek license) */
	DRIVER( viprp1ua )	/* (c) 1995 Seibu Kaihatsu (Fabtek license) */
	DRIVER( viprp1j )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( viprp1s )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( viprp1h )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( viprp1t )	/* (c) 1995 Seibu Kaihatsu (Tuning license) */
	DRIVER( viprp1pt )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( viprp1ot )	/* (c) 1995 Seibu Kaihatsu (Tuning license) */
	DRIVER( viprp1oj )	/* (c) 1995 Seibu Kaihatsu */
	DRIVER( viprp1hk )	/* (c) 1995 Seibu Kaihatsu (Metrotainment license) */

	DRIVER( ejanhs )	/* (c) 1996 Seibu Kaihatsu */

	DRIVER( rdft )		/* (c) 1996 Seibu Kaihatsu (Tuning license) */
	DRIVER( rdftj )		/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftja )	/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftu )		/* (c) 1996 Seibu Kaihatsu (Fabtek license) */
	DRIVER( rdftauge )	/* (c) 1996 Seibu Kaihatsu (Tuning license) */
	DRIVER( rdftua )	/* (c) 1996 Seibu Kaihatsu (Fabtek license) */
	DRIVER( rdftjb )	/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftau )	/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftam )	/* (c) 1996 Seibu Kaihatsu (Metrotainment license) */
	DRIVER( rdftadi )	/* (c) 1996 Seibu Kaihatsu (Dream Island license) */
	DRIVER( rdfta )		/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftgb )	/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftgr )	/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftit )	/* (c) 1996 Seibu Kaihatsu */
	DRIVER( rdftadia )	/* (c) 1996 Seibu Kaihatsu (Dream Island license) */
	DRIVER( rdfts )		/* (c) 1996 Seibu Kaihatsu (Explorer System Corp. license) */

	DRIVER( rdft2 )		/* (c) 1997 Seibu Kaihatsu (Tuning license) */
	DRIVER( rdft2j )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2a )	/* (c) 1997 Seibu Kaihatsu (Metrotainment license) */
	DRIVER( rdft2s )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2ja )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2aa )	/* (c) 1997 Seibu Kaihatsu (Dream Island license) */
	DRIVER( rdft2it )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2jb )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2jc )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2t )	/* (c) 1997 Seibu Kaihatsu */
	DRIVER( rdft2u )	/* (c) 1997 Seibu Kaihatsu (Fabtek license) */
	DRIVER( rdft2us )	/* (c) 1997 Seibu Kaihatsu (Fabtek license) */
	DRIVER( rdft22kc )	/* (c) 2000 Seibu Kaihatsu */

	DRIVER( rfjet )		/* (c) 1998 Seibu Kaihatsu (Tuning license) */
	DRIVER( rfjetu )	/* (c) 1998 Seibu Kaihatsu (Fabtek license) */
	DRIVER( rfjetj )	/* (c) 1998 Seibu Kaihatsu */
	DRIVER( rfjeta )	/* (c) 1998 Seibu Kaihatsu (Dream Island license) */
	DRIVER( rfjett )	/* (c) 1998 Seibu Kaihatsu */
	DRIVER( rfjets )	/* (c) 1999 Seibu Kaihatsu */
	DRIVER( rfjetsa )	/* (c) 1999 Seibu Kaihatsu */
	DRIVER( rfjet2kc )	/* (c) 2000 Seibu Kaihatsu */

	DRIVER( ejsakura )	/* (c) 1999 Seibu Kaihatsu */
	DRIVER( ejsakura12 )	/* (c) 1999 Seibu Kaihatsu */

	/* Tad games (Tad games run on Seibu hardware) */
	DRIVER( cabal )		/* (c) 1988 Tad */
	DRIVER( cabala )	/* (c) 1988 Tad + Alpha Trading license */
	DRIVER( cabalus )	/* (c) 1988 Tad + Fabtek license */
	DRIVER( cabalus2 )	/* (c) 1988 Tad + Fabtek license */
	DRIVER( cabalbl )	/* bootleg */
	DRIVER( toki )		/* (c) 1989 Tad (World) */
	DRIVER( tokia )		/* (c) 1989 Tad (World) */
	DRIVER( juju )		/* (c) 1989 Tad (Japan) */
	DRIVER( tokiu )		/* (c) 1989 Tad + Fabtek license (US) */
	DRIVER( tokib )		/* bootleg */
	DRIVER( bloodbro )	/* (c) 1990 Tad */
	DRIVER( bloodbroja )	/* (c) 1990 Tad */
	DRIVER( bloodbroj )	/* (c) 1990 Tad */
	DRIVER( weststry )	/* bootleg */
	DRIVER( skysmash )	/* (c) 1990 Nihon System Inc. */
	DRIVER( legionna )	/* (c) 1992 TAD Corporation (World) */
	DRIVER( legionnau )	/* (c) 1992 TAD Corporation (Fabtek license) (US) */
	DRIVER( heatbrl )	/* (c) 1992 TAD Corporation (World version 3) */
	DRIVER( heatbrl2 )	/* (c) 1992 TAD Corporation (World version 2) */
	DRIVER( heatbrlo )	/* (c) 1992 TAD Corporation (World old version) */
	DRIVER( heatbrlu )	/* (c) 1992 TAD Corporation (US) */
	DRIVER( godzilla )	/* (c) 1993 Banpresto */
	DRIVER( denjinmk )	/* (c) 1994 Winkysoft (Banpresto license) */
	DRIVER( denjinmka )	/* (c) 1994 Winkysoft (Banpresto license) */
	DRIVER( grainbow )	/* (c) 1993 Banpresto */
	DRIVER( cupsoc )	/* (c) 1992 Seibu Kaihatsu */
	DRIVER( cupsocs2 )	/* (c) 1992 Seibu Kaihatsu */
	DRIVER( olysoc92 )	/* (c) 1992 Seibu Kaihatsu */
	DRIVER( cupsocsb )	/* bootleg */
	DRIVER( goal92 )	/* bootleg */

	/* Jaleco games */
	DRIVER( exerion )	/* (c) 1983 Jaleco */
	DRIVER( exeriont )	/* (c) 1983 Jaleco + Taito America license */
	DRIVER( exerionb )	/* bootleg */
	DRIVER( fcombat )	/* (c) 1985 Jaleco */
	DRIVER( pturn )		/* (c) 1984 Jaleco */
	DRIVER( ddayjlc )	/* (c) 1984 Jaleco */
	DRIVER( ddayjlca )	/* (c) 1984 Jaleco */
	DRIVER( formatz )	/* (c) 1984 Jaleco */
	DRIVER( aeroboto )	/* (c) 1984 Williams */
	DRIVER( citycon )	/* (c) 1985 Jaleco */
	DRIVER( citycona )	/* (c) 1985 Jaleco */
	DRIVER( cruisin )	/* (c) 1985 Jaleco/Kitkorp */
	DRIVER( momoko )	/* (c) 1986 Jaleco */
	DRIVER( argus )		/* (c) 1986 Jaleco */
	DRIVER( valtric )	/* (c) 1986 Jaleco */
	DRIVER( butasan )	/* (c) 1987 Jaleco */
	DRIVER( butasanj )	/* (c) 1987 Jaleco */
	DRIVER( psychic5 )	/* (c) 1987 Jaleco */
	DRIVER( psychic5j )	/* (c) 1987 Jaleco */
	DRIVER( bombsa )
	DRIVER( ginganin )	/* (c) 1987 Jaleco */
	DRIVER( ginganina )	/* (c) 1987 Jaleco */
	DRIVER( skyfox )	/* (c) 1987 Jaleco + Nichibutsu USA license */
	DRIVER( exerizerb )	/* bootleg */
	DRIVER( nhomerun )	/* (c) 1988 Jaleco */
	DRIVER( homerun )	/* (c) 1988 Jaleco */
	DRIVER( dynashot )
	DRIVER( ganjaja )
	DRIVER( bigrun )	/* (c) 1989 Jaleco */
	DRIVER( cischeat )	/* (c) 1990 Jaleco */
	DRIVER( f1gpstar )	/* (c) 1991 Jaleco */
	DRIVER( f1gpstar2 )	/* (c) 1991 Jaleco */
	DRIVER( armchmp2 )	/* (c) 1992 Jaleco */
	DRIVER( armchmp2o )	/* (c) 1992 Jaleco */
	DRIVER( wildplt )	/* (c) 1992 Jaleco */
	DRIVER( f1gpstr2 )	/* (c) 1993 Jaleco */
	DRIVER( scudhamm )	/* (c) 1994 Jaleco */
	DRIVER( scudhamma )	/* (c) 1994 Jaleco */
	DRIVER( tetrisp2 )	/* (c) 1997 Jaleco */
	DRIVER( tetrisp2j )	/* (c) 1997 Jaleco */
	DRIVER( stepstag )	/* (c) 1999 Jaleco */
	DRIVER( rockn )		/* (c) 1999 Jaleco */
	DRIVER( rockna )	/* (c) 1999 Jaleco */
	DRIVER( rockn2 )	/* (c) 1999 Jaleco */
	DRIVER( rocknms )	/* (c) 1999 Jaleco */
	DRIVER( rockn3 )	/* (c) 1999 Jaleco */
	DRIVER( rockn4 )	/* (c) 2000 Jaleco */

	/* Jaleco Mega System 1 games */
	DRIVER( lomakai )	/* (c) 1988 (World) */
	DRIVER( makaiden )	/* (c) 1988 (Japan) */
	DRIVER( p47 )		/* (c) 1988 */
	DRIVER( p47j )		/* (c) 1988 (Japan) */
	DRIVER( kickoff )	/* (c) 1988 (Japan) */
	DRIVER( tshingen )	/* (c) 1988 (Japan) */
	DRIVER( tshingena )	/* (c) 1988 (Japan) */
	DRIVER( kazan )		/* (c) 1988 (World) */
	DRIVER( iganinju )	/* (c) 1988 (Japan) */
	DRIVER( astyanax )	/* (c) 1989 */
	DRIVER( lordofk )	/* (c) 1989 (Japan) */
	DRIVER( hachoo )	/* (c) 1989 */
	DRIVER( jitsupro )	/* (c) 1989 (Japan) */
	DRIVER( plusalph )	/* (c) 1989 */
	DRIVER( stdragon )	/* (c) 1989 */
	DRIVER( rodland )	/* (c) 1990 */
	DRIVER( rodlandj )	/* (c) 1990 (Japan) */
	DRIVER( rodlandjb )	/* bootleg */
	DRIVER( avspirit )	/* (c) 1991 */
	DRIVER( phantasm )	/* (c) 1991 (Japan) */
	DRIVER( edf )		/* (c) 1991 */
	DRIVER( edfu )		/* (c) 1991 */
	DRIVER( 64street )	/* (c) 1991 */
	DRIVER( 64streetj )	/* (c) 1991 (Japan) */
	DRIVER( soldam )	/* (c) 1992 */
	DRIVER( soldamj )	/* (c) 1992 (Japan) */
	DRIVER( bigstrik )	/* (c) 1992 */
	DRIVER( bigstrkb )	/* bootleg on different hardware */
	DRIVER( bestleag )	/* bootleg, by Playmark? */
	DRIVER( chimerab )	/* (c) 1993 */
	DRIVER( cybattlr )	/* (c) 1993 */
	DRIVER( peekaboo )	/* (c) 1993 */
	DRIVER( inyourfa )      /* (c) 1991 (North America, Prototype) */

	/* Jaleco Mega System 1 games */
	DRIVER( hayaosi2 )	/* (c) 1994 */
	DRIVER( bbbxing )	/* (c) 1994 */
	DRIVER( suchie2 )	/* (c) 1994 */
	DRIVER( suchie2o )	/* (c) 1994 */
	DRIVER( desertwr )	/* (c) 1995 */
	DRIVER( gametngk )	/* (c) 1995 */
	DRIVER( tetrisp )	/* (c) 1995 Jaleco / BPS */
	DRIVER( p47aces )	/* (c) 1995 */
	DRIVER( p47acesa )	/* (c) 1995 */
	DRIVER( akiss )		/* (c) 1995 */
	DRIVER( gratia )	/* (c) 1996 */
	DRIVER( gratiaa )	/* (c) 1996 */
	DRIVER( kirarast )	/* (c) 1996 */
	DRIVER( tp2m32 )	/* (c) 1997 */
	DRIVER( wpksocv2 )
	DRIVER( f1superb )	/* (c) 1994 */

	/* Video System Co. games */
	DRIVER( rabiolep )	/* (c) 1987 V-System Co. (Japan) */
	DRIVER( rpunch )	/* (c) 1987 V-System Co. + Bally/Midway/Sente license (US) */
	DRIVER( svolley )	/* (c) 1989 V-System Co. (Japan) */
	DRIVER( svolleyk )	/* (c) 1989 V-System Co. (Korea) */
	DRIVER( svolleyu )	/* (c) 1989 V-System Co. + Data East license (US) */
	DRIVER( tail2nos )	/* [1989] V-System Co. */
	DRIVER( tail2nosa )	/* [1989] V-System Co. */
	DRIVER( sformula )	/* [1989] V-System Co. (Japan) */
	DRIVER( ojankoc )	/* [1986] V-System Co. (Japan) */
	DRIVER( ojankoy )	/* [1986] V-System Co. (Japan) */
	DRIVER( ojanko2 )	/* [1987] V-System Co. (Japan) */
	DRIVER( ccasino )	/* [1987] V-System Co. (Japan) */
	DRIVER( ojankohs )	/* [1988] V-System Co. (Japan) */
	DRIVER( nekkyoku )	/* [1988] Video System Co. (Japan) */
	DRIVER( idolmj )	/* [1988] (c) System Service (Japan) */
	DRIVER( mjnatsu )	/* [1989] Video System presents (Japan) */
	DRIVER( natsuiro )	/* [1989] Video System presents (Japan) */
	DRIVER( mfunclub )	/* [1989] V-System (Japan) */
	DRIVER( daiyogen )	/* [1990] Video System Co. (Japan) */
	DRIVER( nmsengen )	/* (c) 1991 Video System (Japan) */
	DRIVER( fromance )	/* (c) 1991 Video System Co. (Japan) */
	DRIVER( pipedrm )	/* (c) 1990 Video System Co. (US) */
	DRIVER( pipedrmu )	/* (c) 1990 Video System Co. (US) */
	DRIVER( pipedrmj )	/* (c) 1990 Video System Co. (Japan) */
	DRIVER( hatris )	/* (c) 1990 Video System Co. (Japan) */
	DRIVER( hatrisj )	/* (c) 1990 Video System Co. (Japan) */
	DRIVER( spinlbrk )	/* (c) 1990 V-System Co. (World) */
	DRIVER( spinlbrku )	/* (c) 1990 V-System Co. (US) */
	DRIVER( spinlbrkj )	/* (c) 1990 V-System Co. (Japan) */
	DRIVER( pspikes )	/* (c) 1991 Video System Co. (World) */
	DRIVER( pspikesk )	/* (c) 1991 Video System Co. (Korea) */
	DRIVER( svolly91 )	/* (c) 1991 Video System Co. (Japan) */
	DRIVER( pspikesb )	/* bootleg */
	DRIVER( karatblz )	/* (c) 1991 Video System Co. */
	DRIVER( karatblzu )	/* (c) 1991 Video System Co. (US) */
	DRIVER( karatblzj )	/* (c) 1991 Video System / Tecmo (Japan) */
	DRIVER( turbofrc )	/* (c) 1991 Video System Co. */
	DRIVER( aerofgt )	/* (c) 1992 Video System Co. */
	DRIVER( aerofgtb )	/* (c) 1992 Video System Co. */
	DRIVER( aerofgtc )	/* (c) 1992 Video System Co. */
	DRIVER( sonicwi )	/* (c) 1992 Video System Co. (Japan) */
	DRIVER( aerfboot )	/* bootleg */
	DRIVER( wbbc97 )	/* (c) 1997 Comad */
	DRIVER( kickball )	/* (c) 1998 Seoung Youn */
	DRIVER( welltris )	/* (c) 1991 Video System Co. (Japan) */
	DRIVER( welltrisj )	/* (c) 1991 Video System Co. (Japan) */
	DRIVER( quiz18k )	/* (c) 1992 EIM (Welltris hardware) */
	DRIVER( f1gp )		/* (c) 1991 Video System Co. */
	DRIVER( f1gpa )		/* (c) 1991 Video System Co. */
	DRIVER( f1gp2 )		/* (c) 1992 Video System Co. */
	DRIVER( crshrace )	/* (c) 1993 Video System Co. */
	DRIVER( crshrace2 )	/* (c) 1993 Video System Co. */
	DRIVER( taotaido )	/* (c) 1993 Video System Co. */
	DRIVER( taotaidoa )	/* (c) 1993 Video System Co. */
	DRIVER( gstriker )	/* (c) [1993] Human */
	DRIVER( vgoalsoc )
	DRIVER( vgoalsoca )
	DRIVER( twcup94 )       /* (c) 1994 Tecmo */
	DRIVER( twcup94a )      /* (c) 1994 Tecmo */
	DRIVER( suprslam )	/* (c) 1995 Banpresto */
	DRIVER( fromanc2 )	/* (c) 1995 Video System Co. (Japan) */
	DRIVER( fromanc2o )	/* (c) 1995 Video System Co. (Japan) */
	DRIVER( fromancr )	/* (c) 1995 Video System Co. (Japan) */
	DRIVER( fromanc4 )	/* (c) 1998 Video System Co. (Japan) */
	DRIVER( inufuku )	/* (c) 1998 Video System Co. (Japan) */
	DRIVER( 3on3dunk )	/* (c) 1996 Video System Co. */

	/* Psikyo games */
	DRIVER( samuraia )	/* (c) 1993 (World) */
	DRIVER( sngkace )	/* (c) 1993 (Japan) */
	DRIVER( gunbird )	/* (c) 1994 */
	DRIVER( gunbirdk )	/* (c) 1994 */
	DRIVER( gunbirdj )	/* (c) 1994 */
	DRIVER( btlkroad )	/* (c) 1994 */
	DRIVER( s1945 )		/* (c) 1995 */
	DRIVER( s1945a )	/* (c) 1995 */
	DRIVER( s1945j )	/* (c) 1995 */
	DRIVER( s1945nj )	/* (c) 1995 */
	DRIVER( tengai )	/* (c) 1996 */
	DRIVER( tengaij )	/* (c) 1996 */
	DRIVER( s1945ii )	/* (c) 1997 */
	DRIVER( soldivid )	/* (c) 1997 */
	DRIVER( sbomber )	/* (c) 1998 */
	DRIVER( daraku )	/* (c) 1998 */
	DRIVER( gunbird2 )	/* (c) 1998 */
	DRIVER( s1945iii )	/* (c) 1999 */
	DRIVER( dragnblz )	/* (c) 2000 */
	DRIVER( tgm2 )	        /* (c) 2000 */
	DRIVER( tgm2p )	        /* (c) 2000 */
	DRIVER( gnbarich )	/* (c) 2001 */
	DRIVER( mjgtaste )	/* (c) 2002 */
	DRIVER( hotgmck )	/* (c) 1997 */
	DRIVER( hgkairak )	/* (c) 1998 */
	DRIVER( hotgmck3 )	/* (c) 1999 */
	DRIVER( hotgm4ev )	/* (c) 2000 */
	DRIVER( hotgmcki )	/* (c) 2001 */
	DRIVER( loderndf )	/* (c) 2000 */
	DRIVER( loderndfa )	/* (c) 2000 */
	DRIVER( hotdebut )	/* (c) 2000 */

	/* Orca games */
	DRIVER( marineb )	/* (c) 1982 Orca */
	DRIVER( changes )	/* (c) 1982 Orca */
	DRIVER( changesa )	/* (c) 1982 Orca + Eastern Micro Electronics license */
	DRIVER( looper )	/* (c) 1982 Orca */
	DRIVER( springer )	/* (c) 1982 Orca */
	DRIVER( hoccer )	/* (c) 1983 Eastern Micro Electronics, Inc. */
	DRIVER( hoccer2 )	/* (c) 1983 Eastern Micro Electronics, Inc. */
	DRIVER( bcruzm12 )	/* (c) 1983 Sigma Ent. Inc. */
	DRIVER( hopprobo )	/* (c) 1983 Sega */
	DRIVER( wanted )	/* (c) 1984 Sigma Ent. Inc. */
	DRIVER( funkybee )	/* (c) 1982 Orca */
	DRIVER( skylancr )	/* (c) 1983 Orca */
	DRIVER( skylancre )	/* (c) 1983 Orca + Esco Trading Co license */
	DRIVER( zodiack )	/* (c) 1983 Orca + Esco Trading Co license */
	DRIVER( dogfight )	/* (c) 1983 Thunderbolt */
	DRIVER( moguchan )	/* (c) 1982 Orca + Eastern Commerce Inc. license (doesn't appear on screen) */
	DRIVER( percuss )	/* (c) 1981 Orca */
	DRIVER( bounty )	/* (c) 1982 Orca */
	DRIVER( espial )	/* (c) 1983 Thunderbolt, Orca logo is hidden in title screen */
	DRIVER( espialu )	/* (c) 1983 Thunderbolt, Orca logo is hidden in title screen */
	DRIVER( netwars )	/* (c) 1983 Orca + Esco Trading Co license */
	DRIVER( sub )	/* (c) 1985 Sigma */
	DRIVER( akazukin )	/* (c) 1983 Sigma */
	/* Vastar was made by Orca, but when it was finished, Orca had already bankrupted. */
	/* So they sold this game as "Made by Sesame Japan" because they couldn't use */
	/* the name "Orca" */
	DRIVER( vastar )	/* (c) 1983 Sesame Japan */
	DRIVER( vastar2 )	/* (c) 1983 Sesame Japan */
        DRIVER( pprobe )        /* (c) 1985 Crux / Kyugo */
/*
 * other Orca games:
 * 82 Battle Cross                         Kit 2P
 * 82 River Patrol Empire Mfg/Kerstens Ind Ded 2P        HC Action
 * 82 Slalom                               Kit 2P        HC Action
 * 83 Net Wars                                 2P
 * 83 Super Crush                          Kit 2P           Action
 */

	/* Gaelco 2D games */
	DRIVER( mastboy )	/* (c) 1987 - No Ref on the PCB */
	DRIVER( mastboya )	/* (c) 1987 - No Ref on the PCB */
	DRIVER( mastboyi )	/* (c) 1987 - No Ref on the PCB */
	DRIVER( xorwldms )
	DRIVER( xorworld )	/* (c) 1990 - prototype */
	DRIVER( lastkm )
	DRIVER( xorwflat )
	DRIVER( bigkarnk )	/* (c) 1991 - Ref 901112-1 */
	/* Master Boy 2 */	/* (c) 1991 - Ref ??? */
	DRIVER( splash )	/* (c) 1992 - Ref 922804 */
	DRIVER( splash12 )	/* (c) 1992 - Ref 922804 */
	DRIVER( splash10 )	/* (c) 1992 - Ref 922804 */
	DRIVER( paintlad )	/* (c) 1992 - ver 1.3 */
	DRIVER( roldfrog )	/* not a gaelco game but based on splash code */
	DRIVER( roldfroga )	/* not a gaelco game but based on splash code */
	DRIVER( rebus )		/* not a gaelco game but on similar hw to splash */
	DRIVER( funystrp )	/* not a gaelco game but on similar hw to splash */
	DRIVER( puckpepl )	/* not a gaelco game but on similar hw to splash */
	DRIVER( thoop )		/* (c) 1992 - Ref 922804/1 */
	DRIVER( squash )	/* (c) 1992 - Ref 922804/2 */
	DRIVER( wrally )	/* (c) 1993 - Ref 930705 */
	DRIVER( wrallyd )	/* (c) 1993 - Ref 930705 */
	DRIVER( wrallyc )	/* (c) 1993 - Ref 930705 */
	DRIVER( glass )		/* (c) 1993 - Ref 931021 */
	DRIVER( glasskr )	/* (c) 1994 - Ref 931021 Anime girls, unprotected */
	DRIVER( glass10 )	/* (c) 1993 - Ref 931021 */
	DRIVER( glass10a )	/* (c) 1993 - Ref 931021 */
	DRIVER( targeth )	/* (c) 1994 - Ref 940531 */
	DRIVER( quickshts )	/* (c) 1994 - Ref 940531 */
	DRIVER( thoop2 )	/* (c) 1994 - Ref ??? */
	DRIVER( sltpcycl )
	DRIVER( sltpstep )
	DRIVER( sltpstepa )
	DRIVER( aligator )	/* (c) 1994 - Ref 940411 */
	DRIVER( aligators )	/* (c) 1994 - Ref 940411 */
	DRIVER( aligatorun )	/* (c) 1994 - Ref 940411 (unprotected) */
	DRIVER( biomtoy )	/* (c) 1995 - Ref 922804/2 - (unprotected) */
	DRIVER( touchgo )	/* (c) 1995 - Ref 950906 */
	DRIVER( touchgoa )	/* (c) 1995 - Ref 950906 */
	DRIVER( touchgonnac )	/* (c) 1995 - Ref 950906 */
	DRIVER( touchgoun )		/* (c) 1995 - Ref 950510-1 - (unprotected) */
	DRIVER( wrally2 )	/* (c) 1995 - Ref 950510 */
	DRIVER( wrally2b )	/* (c) 1995 - Ref 950510 */
	DRIVER( maniacsp )	/* (c) 1996 - Ref 922804/2 - (prototype) */
	DRIVER( maniacsq )
	DRIVER( maniacsqa )
	DRIVER( snowboara )	/* (c) 1996 - Ref 960419/1 */
	DRIVER( snowboar )	/* (c) 1996 - Ref 960419/1 */
	DRIVER( bang )		/* (c) 1998 - Ref ??? */
	DRIVER( bangb )		/* (c) 1998 - Ref ??? */
	DRIVER( bangj )		/* (c) 1999 - Ref ??? */

	/* Gaelco 3D games */
	DRIVER( speedup )	/* (c) 1996 - Ref ??? */
	DRIVER( speedup12 )	/* (c) 1996 - Ref ??? */
	DRIVER( surfplnt )	/* (c) 1997 - Ref 971223 */
	DRIVER( radikalb )	/* (c) 1998 - Ref ??? */
	DRIVER( radikalba )	/* (c) 1998 - Ref ??? */
	DRIVER( footbpow )

	/*
	 * Remaining Gaelco Games:
	 * 1999: Rolling Extreme
	 * 2000: Football Power
	 * 2001: Smashing Drive
	 * 2002: ATV Track
	 */

	/* Kaneko games */
        DRIVER( jumpkun )       /* (c) 1984 Kaneko */
	DRIVER( hvyunit )	/* (c) 1988 Kaneko + Taito */
	DRIVER( hvyunitj )	/* (c) 1988 Kaneko + Taito (Japan) */
	DRIVER( hvyunitjo )	/* (c) 1988 Kaneko + Taito (Japan Older) */
	DRIVER( hvyunitu )	/* (c) 1988 Kaneko + Taito (USA) */
	DRIVER( djboy )		/* (c) 1989 Kaneko */
	DRIVER( djboyu )	/* (c) 1990 Kaneko */
	DRIVER( djboyj )	/* (c) 1989 Kaneko */
	DRIVER( airbustr )	/* (c) 1990 Kaneko + Namco */
	DRIVER( airbustrj )	/* (c) 1990 Kaneko + Namco (Japan) */
	DRIVER( galpanic )	/* (c) 1990 Kaneko */
	DRIVER( galpanica )	/* (c) 1990 Kaneko */
	DRIVER( galpanicb )	/* (c) 1990 Kaneko */
	DRIVER( galsnew )	/* (c) 1990 Kaneko */
	DRIVER( galpani2 )	/* (c) 1993 Kaneko */
	DRIVER( galpani2t )	/* (c) 1993 Kaneko */
	DRIVER( galpani2j )	/* (c) 1993 Kaneko */
	DRIVER( jchan )		/* (c) 1995 Kaneko */
	DRIVER( jchana )	/* (c) 1995 Kaneko */
	DRIVER( jchan2 )	/* (c) 1995 Kaneko */
	DRIVER( galpani3 )	/* (c) 1995 Kaneko */
	DRIVER( galpani3j )	/* (c) 1995 Kaneko */

	/* Kaneko "AX System" games */
	DRIVER( berlwall )	/* (c) 1991 Kaneko */
	DRIVER( berlwallt )	/* (c) 1991 Kaneko */
	DRIVER( mgcrystl )	/* (c) 1991 Kaneko (World) */
	DRIVER( mgcrystlo )	/* (c) 1991 Kaneko (World) */
	DRIVER( mgcrystlj )	/* (c) 1991 Kaneko + distributed by Atlus (Japan) */
	DRIVER( blazeon )	/* (c) 1992 Atlus */
	DRIVER( blazeonj )	/* (c) 1992 Atlus */
	DRIVER( sandscrp )	/* (c) 1992 Face */
	DRIVER( sandscrpb )	/* (c) 1992 Face */
	DRIVER( explbrkr )	/* (c) 1992 Kaneko */
	DRIVER( bakubrkr )	/* (c) 1992 Kaneko */
	DRIVER( shogwarr )	/* (c) 1992 Kaneko */
	DRIVER( shogwarru )	/* (c) 1992 Kaneko */
	DRIVER( fjbuster )	/* (c) 1992 Kaneko */
	DRIVER( brapboys )	/* (c) 1992 Kaneko */
	DRIVER( brapboyspj )	/* (c) 1992 Kaneko */
	DRIVER( wingforc  )     /* (c) 1993 Atlus (Japan, prototype) */
        DRIVER( packbang )      /* (c) 1994 Kaneko */
	DRIVER( bloodwar )	/* (c) 1994 Kaneko */
	DRIVER( bonkadv )	/* (c) 1994 Kaneko */
	DRIVER( gtmr )		/* (c) 1994 Kaneko */
	DRIVER( gtmra )		/* (c) 1994 Kaneko */
	DRIVER( gtmre )		/* (c) 1994 Kaneko */
	DRIVER( gtmrusa )	/* (c) 1994 Kaneko (US) */
	DRIVER( gtmr2 )		/* (c) 1995 Kaneko */
	DRIVER( gtmr2a )	/* (c) 1995 Kaneko */
	DRIVER( gtmr2u )	/* (c) 1995 Kaneko */
	DRIVER( gtmr2ua )	/* (c) 1995 Kaneko */


	/* Kaneko "Super Nova System" games */
	DRIVER( skns )
	DRIVER( galpani4 )	/* (c) 1996 Kaneko (Japan) */
	DRIVER( galpani4j )	/* (c) 1996 Kaneko (Japan) */
	DRIVER( galpanis )	/* (c) 1997 Kaneko (Japan) */
	DRIVER( galpanisj )	/* (c) 1997 Kaneko (Japan) */
	DRIVER( sengekis )	/* (c) 1997 Kaneko / Warashi (Asia) */
	DRIVER( sengekisj )	/* (c) 1997 Kaneko / Warashi (Japan) */
	DRIVER( vblokbrk )	/* (c) 1997 Kaneko / Mediaworks (Asia) */
	DRIVER( vblokbrka )	/* (c) 1997 Kaneko / Mediaworks (Asia) */
	DRIVER( sarukani )	/* (c) 1997 Kaneko / Mediaworks (Japan) */
	DRIVER( cyvern )	/* (c) 1998 Kaneko (Japan) */
	DRIVER( cyvernj )	/* (c) 1998 Kaneko (Japan) */
	DRIVER( galpans3 )
	DRIVER( galpans2 )	/* (c) 1999 Kaneko (Japan) */
	DRIVER( galpans2j )	/* (c) 1999 Kaneko (Japan) */
	DRIVER( panicstr )	/* (c) 1999 Kaneko (Japan) */
	DRIVER( senknow )	/* (c) 1999 Kaneko / Kouyousha (Japan) */
	DRIVER( gutsn )		/* (c) 2000 Kaneko / Kouyousha (Japan) */
	DRIVER( puzzloop )	/* (c) 1998 Mitchell (Europe) */
	DRIVER( puzzloope )	/* (c) 1998 Mitchell (Europe) */
	DRIVER( puzzloopj )	/* (c) 1998 Mitchell (Japan) */
	DRIVER( puzzloopk )	/* (c) 1998 Mitchell (Korea) */
	DRIVER( puzzloopu )	/* (c) 1998 Mitchell (USA) */
	DRIVER( jjparads )	/* (c) 1996 Electro Design Co. (Japan) */
	DRIVER( jjparad2 )	/* (c) 1997 Electro Design Co. (Japan) */
	DRIVER( ryouran )	/* (c) 1998 Electro Design Co. (Japan) */
	DRIVER( ryourano )	/* (c) 1998 Electro Design Co. (Japan) */
	DRIVER( teljan )	/* (c) 1999 Electro Design Co. (Japan) */

	/* Seta games */
	DRIVER( hanaawas )	/* (c) SetaKikaku */
	DRIVER( speedatk )	/* CB-0 (c) SetaKikaku */
	DRIVER( srmp2 )		/* UB or UC?? (c) 1987 */
	DRIVER( srmp3 )		/* ZA-0? (c) 1988 */
	DRIVER( mjyuugi )	/* (c) 1990 Visco */
	DRIVER( mjyuugia )	/* (c) 1990 Visco */
	DRIVER( ponchin )	/* (c) 1991 Visco */
	DRIVER( ponchina )	/* (c) 1991 Visco */
	DRIVER( tndrcade )	/* UA-0 (c) 1987 Taito */
	DRIVER( tndrcadej )	/* UA-0 (c) 1987 Taito */
	DRIVER( twineagl )	/* UA-2 (c) 1988 + Taito license */
	DRIVER( downtown )	/* UD-2 (c) 1989 + Romstar or Taito license (DSW) */
	DRIVER( downtown2 )	/* UD-2 (c) 1989 + Romstar or Taito license (DSW) */
	DRIVER( downtownp )	/* UD-2 (c) 1989 + Romstar or Taito license (DSW) */
	DRIVER( downtownj )	/* bootleg */
	DRIVER( usclssic )	/* UE   (c) 1989 + Romstar or Taito license (DSW) */
	DRIVER( calibr50 )	/* UH   (c) 1989 + Romstar or Taito license (DSW) */
	DRIVER( arbalest )	/* UK   (c) 1989 + Jordan, Romstar or Taito license (DSW) */
	DRIVER( metafox )	/* UP   (c) 1989 + Jordan, Romstar or Taito license (DSW) */
	DRIVER( drgnunit )	/* (c) 1989 Athena / Seta + Romstar or Taito license (DSW) */
	DRIVER( wits )		/* (c) 1989 Athena (Visco license) */
	DRIVER( thunderl )	/* (c) 1990 Seta + Romstar or Visco license (DSW) */
	DRIVER( wiggie )	/* (c) 1994 Promat (not genuine seta hardware, but based on thunderl code) */
	DRIVER( rezon )		/* (c) 1992 Allumer */
	DRIVER( rezono )	/* (c) 1991 Allumer */
	DRIVER( stg )		/* (c) 1991 Athena / Tecmo */
	DRIVER( pairlove )	/* (c) 1991 Athena */
	DRIVER( blandia )	/* (c) 1992 Allumer */
	DRIVER( blandiap )	/* (c) 1992 Allumer */
	DRIVER( blockcar )	/* (c) 1992 Visco */
	DRIVER( qzkklogy )	/* (c) 1992 Tecmo */
	DRIVER( neobattl )	/* (c) 1992 Banpresto / Sotsu Agency. Sunrise */
	DRIVER( umanclub )	/* (c) 1992 Tsuburaya Prod. / Banpresto */
	DRIVER( zingzip )	/* UY   (c) 1992 Allumer + Tecmo */
	DRIVER( atehate )	/* (C) 1993 Athena */
	DRIVER( jjsquawk )	/* (c) 1993 Athena / Able */
	DRIVER( kamenrid )	/* (c) 1993 Toei / Banpresto */
	DRIVER( madshark )	/* (c) 1993 Allumer */
	DRIVER( msgundam )	/* (c) 1993 Banpresto */
	DRIVER( msgundam1 )	/* (c) 1993 Banpresto */
	DRIVER( daioh )		/* (C) 1993 Athena */
	DRIVER( daioha )	/* (C) 1993 Athena */
	DRIVER( oisipuzl )	/* (c) 1993 SunSoft / Atlus */
	DRIVER( triplfun )	/* bootleg */
	DRIVER( utoukond )	/* (c) 1993 Banpresto + Tsuburaya Prod. */
	DRIVER( qzkklgy2 )	/* (c) 1993 Tecmo */
	DRIVER( wrofaero )	/* (c) 1993 Yang Cheng */
	DRIVER( eightfrc )	/* (c) 1994 Tecmo */
	DRIVER( kiwame )	/* (c) 1994 Athena */
	DRIVER( orbs )
	DRIVER( keroppi )	/* (c) 1995 American Sammy */
	DRIVER( krzybowl )	/* (c) 1994 American Sammy */
	DRIVER( extdwnhl )	/* (c) 1995 Sammy Japan */
	DRIVER( gundhara )	/* (c) 1995 Banpresto */
	DRIVER( sokonuke )	/* (c) 1995 Sammy Industries */
	DRIVER( zombraid )	/* (c) 1995 American Sammy */
	DRIVER( crazyfgt )	/* (c) 1998 Subsino */

	DRIVER( gundamex )	/* (c) 1994 Banpresto */
	DRIVER( grdians )	/* (c) 1995 Banpresto */
	DRIVER( mj4simai )	/* (c) 1996 Maboroshi Ware */
	DRIVER( myangel )	/* (c) 1996 Namco */
	DRIVER( myangel2 )	/* (c) 1997 Namco */
	DRIVER( pzlbowl )	/* (c) 1999 Nihon System / Moss */
	DRIVER( penbros )	/* (c) 2000 Subsino */
	DRIVER( deerhunt  )     /* (c) 2000 American Sammy */
	DRIVER( deerhunta )     /* (c) 2000 American Sammy */
	DRIVER( deerhuntb )     /* (c) 2000 American Sammy */
	DRIVER( turkhunt )      /* (c) 2001 American Sammy */
	DRIVER( wschamp )       /* (c) 2001 American Sammy */
	DRIVER( wschampa )      /* (c) 2001 American Sammy */
	DRIVER( trophyh )       /* (c) 2002 American Sammy */


	/* SSV System (Seta, Sammy, Visco) games */
	DRIVER( srmp4 )		/* (c) 1993 Seta */
	DRIVER( srmp4o )	/* (c) 1993 Seta */
	DRIVER( twineag2 )	/* (c) 1994 Seta */
	DRIVER( srmp7 )		/* (c) 1997 Seta */
	DRIVER( dynagear )	/* (c) 1993 Sammy */
	DRIVER( survarts )	/* (c) 1993 Sammy */
	DRIVER( survartsu )	/* (c) 1993 Sammy (American) */
	DRIVER( survartsj )	/* (c) 1993 Sammy (Japan) */
	DRIVER( eaglshot )	/* (c) 1994 Sammy */
	DRIVER( eaglshotj )	/* (c) 1994 Sammy */
	DRIVER( hypreact )	/* (c) 1995 Sammy */
	DRIVER( hypreac2 )	/* (c) 1997 Sammy */
	DRIVER( sxyreact )	/* (c) 1998 Sammy */
	DRIVER( sxyreac2 )	/* (c) 1999 Sammy */
	DRIVER( cairblad )	/* (c) 1999 Sammy */
	DRIVER( pastelis )
	DRIVER( keithlcy )	/* (c) 1993 Visco */
	DRIVER( drifto94 )	/* (c) 1994 Visco */
	DRIVER( janjans1 )	/* (c) 1996 Visco */
	DRIVER( stmblade )	/* (c) 1996 Visco */
	DRIVER( stmbladej )	/* (c) 1996 Visco */
	DRIVER( jsk )		/* (c) 1997 Visco */
	DRIVER( koikois2 ) 	/* (c) 1997 Visco */
	DRIVER( mslider )	/* (c) 1997 Visco / Datt Japan */
	DRIVER( ryorioh )	/* (c) 1998 Visco */
	DRIVER( janjans2 )	/* (c) 2000 Visco */
	DRIVER( vasara )	/* (c) 2000 Visco */
	DRIVER( vasara2 )	/* (c) 2001 Visco */
	DRIVER( vasara2a )	/* (c) 2001 Visco */

	DRIVER( ultrax )	/* (c) 1995 Banpresto */
	DRIVER( ultraxg )	/* (c) 1995 Banpresto */
	DRIVER( gdfs )		/* (c) 1995 Banpresto */

	DRIVER( jclub2v112 )	/* (c) 1996 Seta */
	DRIVER( darkhors )	/* bootleg of Jockey Club II */

	/* ST-0016 based games (ST-0016 is a z80 / gfx / sound all in one) */
	/* plain ST-0016 */
	DRIVER( renju )		/* (c) 1994 Visco */
	DRIVER( nratechu )	/* (c) 1996 Seta */
	/* R3000 + ST-0016 */
	DRIVER( srmp5 )		/* (c) 199? Seta */
	DRIVER( speglsht )	/* (c) 1994 Seta */
	/* V810 + ST-0016 */
	DRIVER( mayjinsn )	/* (c) 1994 Seta */
	DRIVER( mayjisn2 )	/* (c) 1994 Seta */

	/* Seta System S12 */
	DRIVER( srmp6 )		/* (c) 1996 Seta (Japan) */

	/* Seta Aleck64 and similar (N64 based) */
	DRIVER( aleck64 )
	DRIVER( 11beat )
	DRIVER( starsldr )
	DRIVER( vivdolls )
	DRIVER( twrshaft )
	DRIVER( doncdoon )
	DRIVER( kurufev )
	DRIVER( mtetrisc )

	/* Atlus games */
	DRIVER( powerins )	/* (c) 1993 Atlus */
	DRIVER( powerinsj )	/* (c) 1993 Atlus (Japan) */
	DRIVER( powerinsa )	/* bootleg */
	DRIVER( powerinsb )	/* bootleg */
	DRIVER( ohmygod )	/* (c) 1993 Atlus (Japan) */
	DRIVER( naname )	/* (c) 1994 Atlus (Japan) */
	DRIVER( blmbycar )	/* (c) 1994 ABM & Gecas - uses same gfx chip as powerins? */
	DRIVER( blmbycaru )	/* (c) 1994 ABM & Gecas - uses same gfx chip as powerins? */
	DRIVER( watrball )	/* (c) 1996 ABM */

	/* Sun Electronics / SunSoft games */
	DRIVER( speakres )	/* [Sun Electronics] */
	DRIVER( stratvox )	/* [1980 Sun Electronics] Taito */
	DRIVER( spacecho )	/* bootleg */
	DRIVER( route16 )	/* (c) 1981 Tehkan/Sun + Centuri license */
	DRIVER( route16c )	/* (c) 1981 Tehkan/Sun + Centuri license */
	DRIVER( route16b )	/* (c) 1981 Tehkan/Sun + Centuri license */
	DRIVER( route16bl )	/* bootleg */
	DRIVER( routex )	/* bootleg */
	DRIVER( jongpute )	/* Taito */
	DRIVER( ttmahjng )	/* Taito */
	DRIVER( runaways )	/* (c) 1979 Sun Electronics */
	DRIVER( dai3wksi )	/* (c) 1979 Sun Electronics */
	DRIVER( warp1 )		/* (c) 1979 Sun Electronics */
	DRIVER( warp1t )	/* (c) 1979 Sun Electronics (Taito license) */
	DRIVER( warp1bl )	/* bootleg */
	DRIVER( fnkyfish )	/* (c) 1981 Sun Electronics */
	DRIVER( kangaroo )	/* (c) 1982 Sun Electronics */
	DRIVER( kangarooa )	/* 136008           (c) 1982 Atari */
	DRIVER( kangaroob )	/* (bootleg) */
	DRIVER( arabian )	/* TVG13 (c) 1983 Sun Electronics */
	DRIVER( arabiana )	/* 136019           (c) 1983 Atari */
	DRIVER( markham )	/* TVG14 (c) 1983 Sun Electronics */
	DRIVER( strnskil )	/* TVG15 (c) 1984 Sun Electronics */
	DRIVER( guiness )	/* TVG15 (c) 1984 Sun Electronics */
	DRIVER( banbam )	/* TVG16 (c) 1984 Sun Electronics */
	DRIVER( pettanp )	/* TVG16 (c) 1984 Sun Electronics (Japan) */
	DRIVER( ikki )		/* TVG17 (c) 1985 Sun Electronics (Japan) */
	DRIVER( farmer )	/* TVG17 (c) 1985 Sun Electronics */
	DRIVER( shanghai )	/* (c) 1988 Sunsoft (Sun Electronics) */
	DRIVER( shanghaij )	/* (c) 1988 Sunsoft (Sun Electronics) */
	DRIVER( shangha2 )	/* (c) 1989 Sunsoft (Sun Electronics) */
	DRIVER( kothello )	/* (c) 1990 Success */
	DRIVER( shangha3 )	/* (c) 1993 Sunsoft */
	DRIVER( shangha3j )	/* (c) 1993 Sunsoft */
	DRIVER( heberpop )	/* (c) 1994 Sunsoft / Atlus */
	DRIVER( blocken )	/* (c) 1994 KID / Visco */
/*
 * Other Sun games
 * 1978 (GT)Block Perfect
 * 1978 (GT)Block Challenger
 * 1979 Galaxy Force
 * 1980 Cosmo Police (Cosmopolis?)
 * 1985 Ikki
 * 1993 Saikyou Battler Retsuden
 * 1995 Shanghai Banri no Choujou (ST-V)
 * 1996 Karaoke Quiz Intro DonDon (ST-V)
 * 1998 Astra Super Stars (ST-V)
 * 1998 Shanghai Mateki Buyuu (TPS)
 */

	/* SunA games */
	DRIVER( goindol )	/* (c) 1987 Sun a Electronics */
	DRIVER( goindolu )	/* (c) 1987 Sun a Electronics */
	DRIVER( goindolj )	/* (c) 1987 Sun a Electronics */
	DRIVER( rrangerb )	/* (c) 1988 SunA + Sharp Image license */
	DRIVER( sranger )	/* (c) 1988 */
	DRIVER( srangerb )	/* bootleg */
	DRIVER( srangerw )	/* (c) 1988 SunA (WDK License) */
	DRIVER( hardhead )	/* (c) 1988 SunA */
	DRIVER( hardheadb )	/* bootleg */
	DRIVER( pop_hh )	/* bootleg */
	DRIVER( sparkman )	/* (c) 1989 SunA */
	DRIVER( starfigh )	/* (c) 1990 SunA */
	DRIVER( hardhea2 )	/* (c) 1991 SunA */
	DRIVER( brickzn )	/* (c) 1992 SunA */
	DRIVER( brickznv4 )	/* (c) 1992 SunA */
	DRIVER( bestbest )
	DRIVER( bssoccer )	/* (c) 1996 SunA */
	DRIVER( uballoon )	/* (c) 1996 SunA */

	/* Dooyong games */
	DRIVER( gundealr )	/* (c) 1990 Dooyong */
	DRIVER( gundealra )	/* (c) 1990 Dooyong */
	DRIVER( gundealrt )	/* (c) 1990 Tecmo */
	DRIVER( yamyam )	/* (c) 1990 Dooyong */
	DRIVER( wiseguy )	/* (c) 1990 Dooyong */
	DRIVER( lastday )	/* (c) 1990 Dooyong */
	DRIVER( lastdaya )	/* (c) 1990 Dooyong */
	DRIVER( gulfstrm )	/* (c) 1991 Dooyong */
	DRIVER( gulfstrmm )	/* (c) 1991 Dooyong + distributed by Media Shoji */
	DRIVER( pollux )	/* (c) 1991 Dooyong */
	DRIVER( polluxa )	/* (c) 1991 Dooyong */
	DRIVER( polluxa2 )	/* (c) 1991 Dooyong */
	DRIVER( flytiger )	/* (c) 1992 Dooyong */
	DRIVER( bluehawk )	/* (c) 1993 Dooyong */
	DRIVER( bluehawkn )	/* (c) 1993 NTC */
	DRIVER( sadari )	/* (c) 1993 NTC */
	DRIVER( gundl94 )	/* (c) 1994 Dooyong */
	DRIVER( primella )	/* (c) 1994 NTC */
	DRIVER( superx )	/* (c) 1994 NTC */
	DRIVER( superxm )	/* (c) 1994 Mitchell */
	DRIVER( rshark )	/* (c) 1995 Dooyong */
	DRIVER( popbingo )	/* (c) 1996 Dooyong */

	/* Tong Electronic games */
	DRIVER( leprechn )	/* (c) 1982 */
	DRIVER( leprechna )	/* (c) 1982 */
	DRIVER( potogold )	/* (c) 1982 */
	DRIVER( piratetr )	/* (c) 1982 */
	DRIVER( beezer )	/* (c) 1982 */
	DRIVER( beezer1 )	/* (c) 1982 */

	/* Comad games */
	DRIVER( pushman )	/* (c) 1990 Comad */
	DRIVER( pushmana )	/* (c) 1990 Comad */
	DRIVER( pushmans )	/* (c) 1990 Comad + American Sammy license */
	DRIVER( bballs )	/* (c) 1991 Comad */
	DRIVER( zerozone )	/* (c) 1993 Comad */
	DRIVER( lvgirl94 )	/* (c) 1994 Comad */
	DRIVER( hotpinbl )	/* (c) 1995 Comad & New Japan System */
	DRIVER( galspnbl )	/* (c) 1996 Comad */
		/* the following ones run on modified Gals Panic hardware */
	DRIVER( fantasia )	/* (c) 1994 Comad & New Japan System */
	DRIVER( supmodel )	/* (c) 1994 Comad & New Japan System */
	DRIVER( newfant )	/* (c) 1995 Comad & New Japan System */
	DRIVER( fantsy95 )	/* (c) 1995 Hi-max Technology Inc. */
	DRIVER( zipzap )	/* (c) 1995 Barko Corp */
	DRIVER( missw96 )	/* (c) 1996 Comad */
	DRIVER( missmw96 )	/* (c) 1996 Comad */
	DRIVER( smissw )
	DRIVER( supmodl2 )
	DRIVER( wownfant )
	DRIVER( fantsia2 )	/* (c) 1997 Comad */
	DRIVER( fantsia2a )	/* (c) 1997 Comad */
	DRIVER( missw02 )
	DRIVER( pgalvip )
	DRIVER( galhustl )	/* (c) 1997 ACE International */

	/* Playmark games */
	DRIVER( sslam )		/* (c) 1993 - hack of Namco's Super World Court */
	DRIVER( sslama )	/* (c) 1993 - hack of Namco's Super World Court */
	DRIVER( powerbal )	/* (c) 1994 */
	DRIVER( powerbals )	/* (c) 1994 */
	DRIVER( magicstk )	/* (c) 1995 */
	DRIVER( bigtwin )	/* (c) 1995 */
	DRIVER( hrdtimes )
	DRIVER( wbeachvl )	/* (c) 1995 */
	DRIVER( wbeachvl2 )	/* (c) 1995 */
	DRIVER( excelsr )	/* (c) 1995 */
	DRIVER( hotmind )	/* (c) 1995 */
	DRIVER( drtomy )	/* (c) 1993 no copyright message (1993 on pcb), some code taken from 'Big Karnak' */
	DRIVER( sderby )	/* (c) 1996 */
	DRIVER( croupier )
	DRIVER( croupiera )
	DRIVER( luckboom )	/* (c) 1996 */

	/* Pacific Novelty games */
	DRIVER( sharkatt )	/* (c) 1980 */
	DRIVER( thief )		/* (c) 1981 */
	DRIVER( natodef )	/* (c) 1982 */
	DRIVER( natodefa )	/* (c) 1982 */
	DRIVER( mrflea )	/* (c) 1982 */

	/* Tecfri games */
	DRIVER( holeland )	/* (c) 1984 */
	DRIVER( crzrally )	/* (c) 1985 */
	DRIVER( crzrallya )	/* (c) 1985 */
	DRIVER( crzrallyg )	/* (c) 1985 */
	DRIVER( speedbal )	/* (c) 1987 */
	DRIVER( speedbala )	/* (c) 1987 */
	DRIVER( speedbalb )	/* (c) 1987 */
	DRIVER( musicbal )	/* (c) 1988 Tecfri / Desystem S.A. */
	DRIVER( sauro )		/* (c) 1987 */
	DRIVER( sauroa )	/* (c) 1987 */
	DRIVER( trckydoc )	/* (c) 1987 */
	DRIVER( trckydoca )	/* (c) 1987 */

	/* Metro games */
	DRIVER( karatour )	/* (c) 1992 Mitchell */
	DRIVER( karatourj )	/* (c) 1992 Mitchell */
	DRIVER( ladykill )	/* Yanyaka + Mitchell license */
	DRIVER( moegonta )	/* Yanyaka (Japan) */
	DRIVER( pangpoms )	/* (c) 1992 */
	DRIVER( pangpomsm )	/* (c) 1992 Mitchell / Metro */
	DRIVER( skyalert )	/* (c) 1992 */
	DRIVER( poitto )	/* (c) 1993 Metro / Able Corp. */
	DRIVER( dharma )	/* (c) 1994 */
	DRIVER( dharmaj )	/* (c) 1994 */
	DRIVER( lastfort )	/* (c) 1994 */
	DRIVER( lastforte )	/* (c) 1994 */
	DRIVER( lastfortg )	/* (c) 1994 */
	DRIVER( toride2g )	/* (c) 1994 */
	DRIVER( toride2gg )	/* (c) 1994 */
	DRIVER( gunmast )	/* (c) 1994 */
	DRIVER( daitorid )	/* (c) 1995 */
	DRIVER( dokyusei )	/* (c) 1995 Make Software / Elf / Media Trading */
	DRIVER( dokyusp )	/* (c) 1995 Make Software / Elf / Media Trading */
	DRIVER( puzzli )	/* (c) 1995 Metro / Banpresto */
	DRIVER( msgogo )	/* (c) 1995 Metro */
	DRIVER( 3kokushi )	/* (c) 1996 Mitchell */
	DRIVER( pururun )	/* (c) 1995 Metro / Banpresto */
	DRIVER( pururuna )	/* (c) 1995 Metro / Banpresto */
	DRIVER( balcube )	/* (c) 1996 */
	DRIVER( mouja )		/* (c) 1996 Etona (Japan) */
	DRIVER( bangball )	/* (c) 1996 Banpresto / Kunihiko Tashiro+Goodhouse */
	DRIVER( batlbubl )	/* (c) 1996 Banpresto / Kunihiko Tashiro+Goodhouse */
	DRIVER( gakusai )	/* (c) 1997 MakeSoft */
	DRIVER( gakusai2 )	/* (c) 1998 MakeSoft */
	DRIVER( blzntrnd )	/* (c) 1994 Human Amusement */
	DRIVER( gstrik2 )	/* (c) 1996 Human Amusement */
	DRIVER( gstrik2j )	/* (c) 1996 Human Amusement */
	DRIVER( hyprduel )	/* (c) 1993 Technosoft (World) */
	DRIVER( hyprduel2 )	/* (c) 1993 Technosoft (Japan) */
	DRIVER( magerror )	/* (c) 199? Technosoft (Japan) */

	/* Venture Line games */
	DRIVER( spcforce )	/* (c) 1980 Venture Line */
	DRIVER( spcforc2 )	/* bootleg */
	DRIVER( meteor )	/* (c) 1981 Venture Line */
	DRIVER( looping )	/* (c) 1982 Video Games GmbH (Europe) */
	DRIVER( loopingu )	/* (c) 1982 Video Games GmbH (Venture Line license) (US) */
	DRIVER( loopingua )	/* (c) 1982 Video Games GmbH (Venture Line license) (US) */
	DRIVER( loopingub )	/* (c) 1982 Video Games GmbH (Venture Line license) (US) */
	DRIVER( skybump )	/* (c) 1982 Venture Line */
	DRIVER( suprridr )	/* (c) 1983 Venture Line + Taito license */

	/* Yun Sung games */
	DRIVER( paradise )	/* (c) >1994 Yun Sung */
	DRIVER( paradlx )	/* (c) >1994 Yun Sung */
	DRIVER( para2dx )	/* (c) 199? Yun Sung */
	DRIVER( tgtbal96 )	/* (c) 1995 Yun Sung */
	DRIVER( tgtballn )	/* (c) 1995 Yun Sung */
	DRIVER( tgtball )	/* (c) 1995 Yun Sung */
	DRIVER( penky )		/* (c) 1996 Yun Sung */
	DRIVER( torus )		/* (c) 1996 Yun Sung */
	DRIVER( madball )	/* (c) 1998 Yun Sung */
	DRIVER( cannball )	/* (c) 1995 Yun Sung / Soft Visio */
	DRIVER( magix )		/* (c) 1995 Yun Sung */
	DRIVER( rocktris )	/* (c) 1994? Yun Sung */
	DRIVER( magicbub )	/* (c) Yun Sung */
	DRIVER( magicbuba )	/* (c) Yun Sung */
	DRIVER( paprazzi )	/* (c) 1996 Yun Sung */
	DRIVER( shocking )	/* (c) 1997 Yun Sung */
	DRIVER( bombkick )	/* (c) 1998 Yun Sung */
	DRIVER( nmg5 )		/* (c) 1998 Yun Sung */
	DRIVER( searchey )	/* (c) 1999 Yun Sung */
	DRIVER( searcheya )	/* (c) 1999 Yun Sung */
	DRIVER( searchp2 )	/* (c) 1999 Yun Sung */
	DRIVER( pclubys )	/* (c) 2000 Yun Sung */
	DRIVER( pclubysa )	/* (c) 2000 Yun Sung */
	DRIVER( garogun )	/* (c) 2000 Yun Sung */
	DRIVER( wondstck )	/* (c) ???? Yun Sung */

	/* Zilec games */
	DRIVER( blueprnt )	/* (c) 1982 Bally Midway (Zilec in ROM 3U, and the programmer names) */
	DRIVER( blueprntj )	/* (c) 1982 Jaleco (Zilec in ROM 3U, and the programmer names) */
	DRIVER( saturnzi )	/* (c) 1983 Jaleco (Zilec in ROM R6, and the programmer names) */
	DRIVER( grasspin )

	/* Fuuki FG-2 games */
	DRIVER( gogomile )	/* (c) 1995 */
	DRIVER( gogomileo )	/* (c) 1995 (Japan) */
	DRIVER( pbancho )	/* (c) 1996 (Japan) */
	DRIVER( pbanchoa )	/* (c) 1996 (Japan) */

	/* Fuuki FG-3 games */
	DRIVER( asurabld )	/* (c) 1998 (Japan) */
	DRIVER( asurabus )	/* (c) 2000 (Japan) */
	DRIVER( asurabusj )	/* (c) 2000 (Japan) */

	/* Unico games */
	DRIVER( drgnmst )	/* (c) 1994 */
	DRIVER( mastfury )	/* (c) 1996 */
	DRIVER( burglarx )	/* (c) 1997 */
	DRIVER( zeropnt )	/* (c) 1998 */
	DRIVER( zeropnta )	/* (c) 1998 */
	DRIVER( zeropnt2 )	/* (c) 1999 */
	DRIVER( silkroad )	/* (c) 1999 */
	DRIVER( goori )	/* (c) 1999 */

	/* Afega games */
	DRIVER( twinactn )	/* (c) 1995 - bootleg of mustang in nmk16.c */
	DRIVER( stagger1 )	/* (c) 1998 */
	DRIVER( redhawk )	/* (c) 1997 */
	DRIVER( redhawkb )	/* (c) 1997 */
	DRIVER( grdnstrm )	/* (c) 1998 */
	DRIVER( grdnstrmk )	/* (c) 1998 */
	DRIVER( bubl2000 )	/* (c) 1998 Tuning */
	DRIVER( hotbubl )	/* (c) 1998 Pandora */
	DRIVER( popspops )	/* (c) 1999 */
	DRIVER( firehawk )	/* (c) 2001 ESD */
	DRIVER( mangchi )	/* (c) 2000 */
	DRIVER( spec2k )	/* (c) 2000 Yona Tech */
	DRIVER( spec2kh )	/* (c) 2000 Yona Tech */

	/* ESD games */
	/* http://www.esdgame.co.kr/english/ */
	DRIVER( multchmp )	/* (c) 1998 (World) */
	DRIVER( multchmp25 )	/* (c) 1998 (World) */
	DRIVER( multchmpk )	/* (c) 1998 (Korea) */
	DRIVER( mchampdx )	/* (c) 1999 ESD */
	DRIVER( mchampdxa )	/* (c) 1999 ESD */
	DRIVER( hedpanic )	/* (c) 2000 ESD */
	DRIVER( hedpanicf )	/* (c) 2000 ESD */
	DRIVER( deluxe5 )	/* (c) 2000 ESD */
	DRIVER( tangtang )	/* (c) 2000 ESD */
	DRIVER( swatpolc )	/* (c) 2001 ESD */

	/* Dyna Electronics / Dynax / Nakanihon games */
	DRIVER( royalmj )	/* (c) 1982 Falcon */
	DRIVER( royalmah )	/* (c) 1982 Falcon */
	DRIVER( suzume )	/*  ??  (c) 1986 Dyna Electronics */
	DRIVER( hnayayoi )	/* "02" (c) 1987 Dyna Electronics */
	DRIVER( dondenmj )	/* "03" (c) 1986 Dyna Electronics */
	DRIVER( hnfubuki )	/* "06" (c) 1987 Dynax */
	DRIVER( mjdiplob )	/* "07" (c) 1987 Dynax */
	DRIVER( untoucha )	/* "08" (c) 1987 Dynax */
	DRIVER( tontonb )	/* "09" (c) 1987 Dynax */
	DRIVER( hanamai )	/* "16" (c) 1988 Dynax */
	DRIVER( majs101b )	/* "17" (c) [1988] Dynax */
	DRIVER( hnkochou )	/* "20" (c) 1989 Dynax */
	DRIVER( mjderngr )	/* "22" (c) 1989 Dynax */
	DRIVER( hjingi )	/* "23" (c) 1990 Dynax */
	DRIVER( hnoridur )	/* "23" (c) 1989 Dynax */
	DRIVER( drgpunch )	/* "24" (c) 1989 Dynax */
	DRIVER( mjfriday )	/* "26" (c) [1989] Dynax */
	DRIVER( jantouki )	/* "27" Jantouki 1989 Dynax */
	DRIVER( mjifb )		/* "29" 1990 Dynax */
	DRIVER( sprtmtch )	/* "31" (c) 1989 Dynax + Fabtek license */
	DRIVER( blktouch )
	DRIVER( cdracula )
	DRIVER( intrgirl )
	DRIVER( maya )		/* (c) 1994 Promat */
	DRIVER( inca )		/* (c) 199? ???? */
	DRIVER( mcnpshnt )	/* "33" Mahjong Campus Hunting 1990 Dynax */
	DRIVER( 7jigen )	/* "37" 7jigen no Youseitachi 1990 Dynax */
	DRIVER( neruton )	/* "45" Neruton Haikujiradan 1990 Dynax */
	DRIVER( shpeng )	/* (c) 1995 WSAC Systems */
	DRIVER( mjdialq2 )	/* "52" (c) 1991 Dynax */
	DRIVER( yarunara )	/* "55" Mahjong Yarunara 1991 Dynax */
	DRIVER( mjangels )	/* "61" Mahjong Angels 1991 Dynax */
	DRIVER( quiztvqq )	/* "64" Quiz TV Gassyuukoku Q&Q 1992 Dynax */
	DRIVER( mmpanic )	/* "70" 1992 Nakanihon/Taito */
	DRIVER( quizchq )	/* "73" (c) 1993 Nakanihon */
	DRIVER( quizchql )	/* "73" (c) 1993 Laxan */
	DRIVER( funkyfig )	/* "74" (c) 1993 Nakanihon + East Technology */
	DRIVER( animaljr )	/* "75" 1993 Nakanihon/Taito */
	DRIVER( animaljrs )	/* "75" 1993 Nakanihon/Taito */
	DRIVER( mjmyster )	/* "?7" 1994 Dynax */
	DRIVER( quiz365 )	/* "78" (c) 1994 Nakanihon */
	DRIVER( quiz365t )	/* "78" (c) 1994 Nakanihon (Taiwan) */
	DRIVER( rongrong )	/* "80" (c) 1994 Nakanihon */
	DRIVER( rongrongg )	/* "80" (c) 1994 Nakanihon */
	DRIVER( mjdchuka )	/*      (c) 1995 Nakanihon */
	DRIVER( nettoqc )	/* "103" (c) 1995 Nakanihon */
	DRIVER( ddenlovj )	/* "113" (c) 1996 Dynax */
	DRIVER( ddenlovr )	/* "113" (c) 1996 Dynax */
	DRIVER( hanakanz )	/* "507" 1996 Dynax */
	DRIVER( hkagerou )	/* "510" Hana Kagerou 1996 Nakanihon */
	DRIVER( realbrk )	/* "600" Billiard Academy Real Break 1998 (Europe)*/
	DRIVER( realbrkk )	/* "600" Billiard Academy Real Break 1998 (Korea)*/
	DRIVER( realbrkj )	/* "523" Billiard Academy Real Break 1998 (Japan)*/
	DRIVER( mjchuuka )	/* "???" (c) 1998 Dynax */
	DRIVER( mjreach1 )	/* "526" Mahjong Reach Ippatsu 1998 Nihon System/Dynax */

	DRIVER( pkgnsh )	/* "505" Pachinko Gindama Shoubu 1998 (Japan) */
	DRIVER( pkgnshdx )	/* "522" Pachinko Gindama Shoubu DX 1998 (Japan) */

	DRIVER( mjelctrn )	/* "???" Mahjong Electron Base parts 2 & 4 */
	DRIVER( mjelct3 )	/* "???" Mahjong Electron Base parts 2 & 3 */
	DRIVER( mjelct3a )	/* "???" Mahjong Electron Base parts 2 & 3 */

	/* Sigma games */
	DRIVER( nyny )		/* (c) 1980 Sigma Ent. Inc. */
	DRIVER( nynyg )		/* (c) 1980 Sigma Ent. Inc. + Gottlieb */
	DRIVER( warcadia )	/* (c) 1982 Sigma Ent. Inc. */
	DRIVER( r2dtank )	/* (c) 1980 Sigma Ent. Inc. */
	DRIVER( spiders )	/* (c) 1981 Sigma Ent. Inc. */
	DRIVER( spiders2 )	/* (c) 1981 Sigma Ent. Inc. */
	DRIVER( spinner )	/* bootleg */
	DRIVER( dodghero )	/* (c) 1997 Sigma */
	DRIVER( sushimar )	/* (c) 1997 Sigma */
	DRIVER( b3rinsya )	/* (c) 1997 Sigma */
	DRIVER( pepsiman )	/* (c) 1997 Sigma */
	DRIVER( tbeastw2 )	/* (c) 1998 Sigma / Transformer Production Company / Takara */
	DRIVER( ucytokyu )	/* (c) 1997 Sigma */
	DRIVER( dashhero )	/* (c) 2000 Sigma */

	/* Sammy Medal Games */
	DRIVER( sammymdl )	/* BIOS */
	DRIVER( kingyosu )	/* (c) 1999 Sammy */
	DRIVER( shatekds )	/* (c) 1999 Sammy */
	DRIVER( animalc )	/* (c) 2000 Sammy */
	DRIVER( itazuram )	/* (c) 2000 Sammy */
	DRIVER( pyenaget )	/* (c) 2000 Sammy */
	DRIVER( tdoboon )	/* (c) 2000 Sammy */
	DRIVER( kotekita )	/* (c) 2001 Sammy */
	DRIVER( gunkids )	/* (c) 2002 Sammy */
	DRIVER( wantouch )	/* (c) 2003 Sammy */
	DRIVER( gocowboy )	/* (c) 2003 Sammy */

	/* IGS games ( www.igs.com.tw ) */
	DRIVER( csk227it )	/* (c) 198? IGS */
	DRIVER( csk234it )	/* (c) 198? IGS */
	DRIVER( iqblock )	/* (c) 1993 */
	DRIVER( grndtour )	/* (c) 1993 */
	DRIVER( cabaret )
	DRIVER( lhb )		/* (c) 1995 */
	DRIVER( drgnwrldv21j )	/* (c) 1995 */
	DRIVER( drgnwrldv20j )	/* (c) 1995 */
	DRIVER( lhb2 )		/* (c) 1996 */
	DRIVER( xymg )		/* (c) 1996 */
	DRIVER( wlcc )		/* (c) 1996 */
	DRIVER( vbowl )		/* (c) 1996 */
	DRIVER( vbowlj )	/* (c) 1996 */
	DRIVER( drgnwrld )	/* (c) 1997 */
	DRIVER( drgnwrldv30 )	/* (c) 1995 */

	DRIVER( lordgun )	/* (c) 1994 */
	DRIVER( lordgunu )	/* (c) 1994 */
	DRIVER( aliencha )	/* (c) 1994 */
	DRIVER( alienchac )	/* (c) 1994 */
	DRIVER( tarzanc )

	/* IGS PGM2 parent sets */
	DRIVER( orleg2 )
	DRIVER( kov2nl )
	DRIVER( ddpdojt )
	DRIVER( kov3 )
	DRIVER( kof98umh )

	/* IGS PGM System Games */
	DRIVER( fearless )
	DRIVER( pgm )
	DRIVER( orlegend )	/* (c) 1997 */
	DRIVER( orlegende )	/* (c) 1997 */
	DRIVER( orlegendc )	/* (c) 1997 */
	DRIVER( orlegend111c )	/* (c) 1997 */
	DRIVER( orlegend105k )	/* (c) 1997 */
	DRIVER( drgw2 )		/* (c) 1997 */
	DRIVER( drgw2100c )	/* (c) 1997 */
	DRIVER( drgw2100j )	/* (c) 1997 */
	DRIVER( drgw3100 )		/* (c) 1998 */
	DRIVER( drgw3 )	/* (c) 1998 */
	DRIVER( kov )		/* (c) 1999 */
	DRIVER( kovplus )	/* (c) 1999 */
	DRIVER( kovplusa )	/* (c) 1999 */
	DRIVER( kov115 )	/* (c) 1999 */
	DRIVER( kov111 )		/* (c) 1999 */
	DRIVER( killbldp )
	DRIVER( svg )
	DRIVER( oldsplus )
	DRIVER( kovshp )
	DRIVER( kovytzy )
	DRIVER( kovsh )		/* (c) 1999 */
	DRIVER( photoy2k )	/* (c) 1999 */
	DRIVER( photoy2k104 )	/* (c) 1999 */
	DRIVER( photoy2k102j )	/* (c) 1999 */
	DRIVER( killbld )	/* (c) 1998 */
	DRIVER( killbld104 )	/* (c) 1998 */
	DRIVER( puzlstar )	/* (c) 1999 */
	DRIVER( puzlstara )	/* (c) 1999 */
	DRIVER( olds )		/* (c) 1998 */
	DRIVER( olds100 )	/* (c) 1998 */
	DRIVER( olds100a )	/* (c) 1998 */
	DRIVER( olds103t )	/* (c) 1998 */
  	DRIVER( kov2 )		/* (c) 2000 */
  	DRIVER( kov2100 )		/* (c) 2000 */
 	DRIVER( kov2106 )	/* (c) 2000 */
  	DRIVER( kov2p )		/* (c) 2000 */
  	DRIVER( kov2p204 )		/* (c) 2000 */
	DRIVER( ddp2 )		/* (c) 2001 */
	DRIVER( ddp2100 )		/* (c) 2001 */
	DRIVER( puzzli2 )	/* (c) 1999 */
	DRIVER( puzzli2s )	/* (c) 2001 */
	DRIVER( martmast )	/* (c) 2001 */
	DRIVER( theglad )
	DRIVER( theglad100 )	/* (c) 2003 */
	DRIVER( dmnfrnt102 )	/* (c) 2002 */
	DRIVER( dmnfrnt )	/* (c) 2002 */
	DRIVER( py2k2 )

	DRIVER( mushisam )
	DRIVER( mushisama )
	DRIVER( mushisamb )
	DRIVER( ibara )
	DRIVER( ibarao )
	DRIVER( ibarablk )
	DRIVER( ibarablka )
	DRIVER( espgal2 )
	DRIVER( espgal2a )
	DRIVER( espgal2b )
	DRIVER( mushitam )
	DRIVER( mushitama )
	DRIVER( pinkswts )
	DRIVER( pinkswtsa )
	DRIVER( pinkswtsb )
	DRIVER( pinkswtsx )
	DRIVER( pinkswtssc )
	DRIVER( futari15 )
	DRIVER( futari15a )
	DRIVER( futari10 )
	DRIVER( futaribl )
	DRIVER( futariblj )
	DRIVER( mmpork )
	DRIVER( deathsml )
	DRIVER( dsmbl )
	DRIVER( ddpdfk )
	DRIVER( ddpdfk10 )
	DRIVER( dfkbl )
	DRIVER( mmmbanc )
	DRIVER( ddp3 )
	DRIVER( ddpdoj )
	DRIVER( ddpdoja )
	DRIVER( ddpdojb )
	DRIVER( ddpdojblkb )
	DRIVER( ket )
	DRIVER( keta )
	DRIVER( ketb )
	DRIVER( ketikd )
	DRIVER( ketarr )
	DRIVER( espgal )
	DRIVER( akatana )
	DRIVER( akatanaultd )
	DRIVER( ddpsdoj )
	DRIVER( deathsml01 )
	DRIVER( ddpsdojo )
	DRIVER( sdojak )
	DRIVER( sdoja )
	DRIVER( sdojb )
	DRIVER( ibaracs )
	DRIVER( ibarablkcs )
	DRIVER( futari15bc )
	DRIVER( futariblc )
	DRIVER( futaribljc )
	DRIVER( msmatsuri )

	/* RamTek games */
	DRIVER( hitme )		/* (c) 1976 Ramtek */
	DRIVER( hitme1 )	/* (c) 1976 Ramtek */
	DRIVER( mirco21 )	/* (c) 197? Mirco */
	DRIVER( barricad )	/* (c) 1976 Ramtek */
	DRIVER( brickyrd )	/* (c) 1976 Ramtek */
	DRIVER( starcrus )	/* (c) 1977 Ramtek */

	/* Omori games */
	DRIVER( shuttlei )	/* (c) 197? Omori */
	DRIVER( dodgeman )
	DRIVER( battlex )	/* (c) 1982 Omori E. Co., Ltd. */
	DRIVER( carjmbre )	/* (c) 1983 Omori Electric Co., Ltd. */
	DRIVER( popper )	/* (c) 1983 Omori Electric Co., Ltd. */

	/* TCH games */
	DRIVER( speedspn )	/* (c) 1994 */
	DRIVER( mstworld )	/* (c) 1994 */

	DRIVER( kickgoal )	/* (c) 1995 */
	DRIVER( actionhw )	/* (c) 1995 */
        DRIVER( topdrive )      /* (c) 1995 */

	/* U.S. Games games */
	DRIVER( usg32 )		/* (c) 1987 */
	DRIVER( usg82 )		/* (c) 1988 */
	DRIVER( superten )	/* (c) 1988 */
	DRIVER( usg83x )	/* (c) 1988 */
	DRIVER( usg182 )	/* (c) 1989 */
	DRIVER( usg187c )	/* (c) 1991 */
	DRIVER( usgames )	/* (c) 1992 */

	/* Sanritsu games */
	DRIVER( mermaid )	/* (c) 1982 Rock-ola,  made by Sanritsu */
	DRIVER( yachtmn )	/* (c) 1982 [Sanritsu] Esco */
	DRIVER( rougien )	/* (c) 1982 Sanritsu */
	DRIVER( drmicro )	/* (c) 1983 Sanritsu */
	DRIVER( appoooh )	/* (c) 1984 Sega,  made by Sanritsu */
	DRIVER( robowres )	/* (c) 1986 Sega */
	DRIVER( robowresb )	/* bootleg */
	DRIVER( bankp )		/* (c) 1984 Sega,  made by Sanritsu */
	DRIVER( combh )		/* (c) 1987 Sega / Sanritsu */
	DRIVER( mjkjidai )	/* (c) 1986 Sanritsu */
	DRIVER( mayumi )	/* (c) 1988 Victory L.L.C.,  made by Sanritsu */

	/* Rare games */
	DRIVER( xtheball )	/* (c) 1991 Rare */
	DRIVER( btoads )	/* (c) 1994 Rare */
	DRIVER( kinst )		/* (c) 1994 Rare */
	DRIVER( kinstp )	/* (c) 1994 Rare */
	DRIVER( kinst2 )	/* (c) 1995 Rare */
	DRIVER( kinst2uk )	/* (c) 1995 Rare */

	/* Nihon System games */
	DRIVER( gigas )		/* (c) 1986 bootleg */
	DRIVER( gigasb )	/* (c) 1986 bootleg */
	DRIVER( gigasm2 )	/* (c) 1986 bootleg */
	DRIVER( gigasm2b )	/* (c) 1986 bootleg */
	DRIVER( oigas )		/* (c) 1986 bootleg */
	DRIVER( omega )		/* (c) 1986 Nihon System */
	DRIVER( omegaa )	/* (c) 1986 Nihon System */
	DRIVER( pbillrd )	/* (c) 1987 Nihon System */
	DRIVER( pbillrds )	/* (c) 1988 Nihon System (+ optional Sega) */
	DRIVER( freekick )	/* (c) 1988 Nihon System (+ optional Sega) */
	DRIVER( freekickb1 )	/* (c) 1987 bootleg */
	DRIVER( countrun )	/* (c) 1988 Nihon System (+ optional Sega) */
	DRIVER( countrunb )	/* (c) 1988 bootleg */
	DRIVER( countrunb2 )	/* (c) 1988 bootleg */

	/* Alba games */
	DRIVER( rmhaihai )	/* (c) 1985 Alba */
	DRIVER( rmhaihib )	/* (c) 1985 Alba */
	DRIVER( rmhaijin )	/* (c) 1986 Alba */
	DRIVER( rmhaisei )	/* (c) 1986 Visco */
	DRIVER( themj )		/* (c) 1987 Visco */
	DRIVER( hanaroku )	/* (c) 1988 Alba */
	DRIVER( yumefuda )	/* (c) 198? Alba */

	/* Home Data games */
	DRIVER( hourouki ) 	/* (c) 1987 Home Data */
	DRIVER( mhgaiden ) 	/* (c) 1987 Home Data */
	DRIVER( mjhokite ) 	/* (c) 1988 Home Data */
	DRIVER( mjclinic ) 	/* (c) 1988 Home Data */
	DRIVER( mrokumei ) 	/* (c) 1988 Home Data */
	DRIVER( lastapos ) 	/* (c) 1988 Home Data */
	DRIVER( reikaids ) 	/* (c) 1988 Home Data */
	DRIVER( mjkojink ) 	/* (c) 1989 Home Data */
	DRIVER( vitaminc ) 	/* (c) 1989 Home Data */
	DRIVER( mjyougo ) 	/* (c) 1989 Home Data */
	DRIVER( lemnangl ) 	/* (c) 1990 Home Data */
	DRIVER( mjkinjas ) 	/* (c) 1991 Home Data */
	DRIVER( battlcry ) 	/* (c) 1991 Home Data */
	DRIVER( jogakuen )	/* Windom corporation */
	DRIVER( mjikaga )	/* Mitchell */

	/* Art & Magic games */
	DRIVER( skimaxx )
	DRIVER( ultennis )	/* (c) 1993 */
	DRIVER( cheesech )	/* (c) 1994 */
	DRIVER( stonebal )	/* (c) 1994 */
	DRIVER( stonebal2 )	/* (c) 1994 */

	/* Taiyo games */
	DRIVER( dynamski )	/* (c) 1984 Taiyo */
	DRIVER( chinhero )	/* (c) 1984 Taiyo */
	DRIVER( chinhero2 )	/* (c) 1984 Taiyo */
	DRIVER( shangkid )	/* (c) 1985 Taiyo + Data East license */
	DRIVER( hiryuken )	/* (c) 1985 Taito */

	/* Tatsumi Games */
	DRIVER( lockon )	/* (c) 1986 */
	DRIVER( apache3 )	/* (c) 1988 */
	DRIVER( apache3a )	/* (c) 1988 */
	DRIVER( apache3b )	/* (c) 1988 */
	DRIVER( roundup5 )	/* (c) 1989 */
	DRIVER( cyclwarr )	/* (c) 1991 */
	DRIVER( cyclwarra )	/* (c) 1991 */
	DRIVER( bigfight )	/* (c) 1992 */

	/* E.F.O. */
	DRIVER( nightmare )

	/* Dell Electronics */
	DRIVER( turrett )

	/* Forte II Games */
	DRIVER( pesadelo )

	/* Screen / Comet */
	DRIVER( pengadvb )
	DRIVER( pengadvb2 )

	/* Haesung */
	DRIVER( sfkick )
	DRIVER( sfkicka )
	DRIVER( spinkick )

	/* Andamiro */
	DRIVER( livequiz )
	DRIVER( hammer )

	/* Sang Ho Soft */
	DRIVER( pzlestar )
	DRIVER( sexyboom )
	DRIVER( sprpuzzle )

	/* Electronic Devices */
	DRIVER( mugsmash )	/* (c) Electronic Devices (Italy) / 3D Games (England) */
	DRIVER( mortalr )
	DRIVER( pzletime )
	DRIVER( stlforce )	/* (c) 1994 Electronic Devices (Italy) / Ecogames S.L. (Spain) */
	DRIVER( fantland )	/* (c) 198? Electronic Devices Italy */
	DRIVER( wheelrun )
	DRIVER( fantlanda )	/* (c) 198? Electronic Devices Italy */
	DRIVER( galaxygn )	/* (c) 1989 Electronic Devices Italy */
	DRIVER( borntofi )	/* (c) International Games? */
	DRIVER( diverboy )	/* (c) 1992 Electronic Devices */
	DRIVER( twinbrat )	/* (c) 1995 */
	DRIVER( twinbratb )	/* (c) 1995 */
	DRIVER( ppmast93 )	/* (c) 1993 Electronic Devices S.R.L. */
	DRIVER( spider )
	DRIVER( twins )		/* (c) 1994 */
	DRIVER( twinsed1 )	/* (c) 1994 */
	DRIVER( mwarr )

	/* Arcadia System */
	DRIVER( ar_bios )
	DRIVER( ar_blast )
	DRIVER( ar_airh )	/* (c) 1988 */
	DRIVER( ar_bowl )	/* (c) 1988 */
	DRIVER( ar_dart )	/* (c) 1987 */
	DRIVER( ar_fast )	/* (c) 1988 */
	DRIVER( ar_ldrb )	/* (c) 1988 */
	DRIVER( ar_ldrba )	/* (c) 1988 */
	DRIVER( ar_ninj )	/* (c) 1987 */
	DRIVER( ar_rdwr )	/* (c) 1988 */
	DRIVER( ar_sdwr )	/* (c) 1988 */
	DRIVER( ar_socc )	/* (c) 1989 */
	DRIVER( ar_spot )	/* (c) 1990 */
	DRIVER( ar_sprg )	/* (c) 1987 */
	DRIVER( ar_xeon )	/* (c) 1988 */
	DRIVER( ar_pm )
	DRIVER( ar_dlta )
	DRIVER( ar_argh )

	/* Sente Super System */
	DRIVER( mquake )

	/* Other Amiga-based games */
	DRIVER( upscope )

	/* Crystal System */
	DRIVER( crysbios )
	DRIVER( crysking )	/* 2001 Brezzasoft. Crystal of the kings */
	DRIVER( evosocc )	/* 2001 Evoga. Evolution Soccer */
	DRIVER( donghaer )	/* 2001 Danbi */
	DRIVER( urachamu )
	DRIVER( topbladv )
	DRIVER( maldaiza )	/* 2002 GamToU */

	/* Bell-Fruit RasterSpeed */
	DRIVER( rotr )
	DRIVER( rotra )
	DRIVER( fbcrazy )

	/* Bell-Fruit Cobra II */
	DRIVER( brkball )

	/* MPU4+Video Board Games */
	DRIVER( v4cmaze3 )	/* 1994 */
	DRIVER( v4cmaze )	/* 1993 */
	DRIVER( v4cmaze_amld )	/* 1993 */
	DRIVER( v4cmaze2 )	/* 1993 */
	DRIVER( v4cmaze2_amld )	/* 1993 */
	DRIVER( v4turnov )	/* 199? */
	DRIVER( v4skltrk )	/* 1992 */
	DRIVER( v4mated )	/* 199? */
	DRIVER( v4mate )	/* 199? */

	/* SemiCom 68020 based hardware */
	DRIVER( baryon )    /* (c) 1997 SemiCom / Tirano */
	DRIVER( baryona )   /* (c) 1997 SemiCom / Tirano */
	DRIVER( cutefght )  /* (c) 1998 SemiCom */
	DRIVER( dreamwld )  /* (c) 2000 SemiCom */
	DRIVER( gaialast )  /* (c) 1999 SemiCom / XESS */
	DRIVER( rolcrush )  /* (c) 1999 Trust / SemiCom */

	/* Other Games */
	DRIVER( astinvad )	/* (c) 1980 Stern */
	DRIVER( kosmokil )	/* bootleg */
	DRIVER( kamikaze )	/* Leijac Corporation */
	DRIVER( spcking2 )
	DRIVER( spaceint )	/* [1980] Shoei */
	DRIVER( spaceintj )	/* [1980] Shoei */
	DRIVER( spacefb )	/* (c) [1980?] Nintendo */
	DRIVER( spacefbe2 )	/* (c) [1980?] Nintendo */
	DRIVER( spacefbg )	/* 834-0031 (c) 1980 Gremlin */
	DRIVER( spacefbb )	/* bootleg */
	DRIVER( spacebrd )	/* bootleg */
	DRIVER( spacedem )	/* (c) 1980 Fortrek + made by Nintendo */
	DRIVER( omegrace )	/* (c) 1981 Midway */
	DRIVER( deltrace )	/* bootleg */
	DRIVER( dday )		/* (c) 1982 Olympia */
	DRIVER( ddayc )		/* (c) 1982 Olympia + Centuri license */
	DRIVER( hexa )		/* D. R. Korea */
	DRIVER( stactics )	/* [1981 Sega] */
	DRIVER( exterm )	/* (c) 1989 Premier Technology - a Gottlieb game */
	DRIVER( kingofb )	/* (c) 1985 Woodplace Inc. */
	DRIVER( ringking )	/* (c) 1985 Data East USA */
	DRIVER( ringking2 )	/* (c) 1985 Data East USA */
	DRIVER( ringking3 )	/* (c) 1985 Data East USA */
	DRIVER( ringkingw )	/* (c) 1985 Woodplace Inc. */
	DRIVER( ambush )	/* (c) 1983 Nippon Amuse Co-Ltd */
	DRIVER( ambushj )	/* (c) 1983 Nippon Amuse Co-Ltd */
	DRIVER( ambushh )	/* (c) 1983 Tecfri */
	DRIVER( ambushv )	/* (c) 1983 Volt Elec co-ltd */
	DRIVER( homo )		/* bootleg */
	DRIVER( cubeqst )
	DRIVER( dlair )
	DRIVER( begas )
	DRIVER( begas1 )
	DRIVER( cobra )
	DRIVER( cobraa )
	DRIVER( rblaster )
	DRIVER( cliffhgr )
	DRIVER( firefox )
	DRIVER( timetrv )
	DRIVER( thayers )
	DRIVER( thayersa )
	DRIVER( aztarac )	/* (c) 1983 Centuri (vector game) */
	DRIVER( mole )		/* (c) 1982 Yachiyo Electronics, Ltd. */
	DRIVER( thehand )	/* (c) 1981 T.I.C. */
	DRIVER( gotya )		/* (c) 1981 Game-A-Tron */
	DRIVER( mrjong )	/* (c) 1983 Kiwako */
	DRIVER( crazyblk )	/* (c) 1983 Kiwako + ECI license */
	DRIVER( blkbustr )	/* (c) 1983 Kiwako + ECI license */
	DRIVER( polyplay )
	DRIVER( polyplay2 )
	DRIVER( polyplay2c )
	DRIVER( amspdwy )	/* no copyright notice, but (c) 1987 Enerdyne Technologies, Inc. */
	DRIVER( amspdwya )	/* no copyright notice, but (c) 1987 Enerdyne Technologies, Inc. */
	DRIVER( pwrkick )	/* (c) 1994 Sunwise */
	DRIVER( burgkids )	/* (c) 1995 Sunwise */
	DRIVER( pyutakun )	/* (c) 1995 Sunwise */
	DRIVER( othldrby )	/* (c) 1995 Sunwise */
	DRIVER( monkichi )	/* (c) 1995 Sunwise */
	DRIVER( mosaic )	/* (c) 1990 Space */
	DRIVER( mosaica )	/* (c) 1990 Space + Fuuki license */
	DRIVER( gfire2 )	/* (c) 1992 Topis Corp */
	DRIVER( tx1 )		/* (c) 1983 Tatsumi */
	DRIVER( tx1jc )		/* (c) 1983 Tatsumi */
	DRIVER( buggyboy )	/* (c) 1985 Tatsumi */
	DRIVER( buggyboyjr )	/* (c) 1986 Tatsumi */
	DRIVER( sprcros2 )	/* (c) 1986 GM Shoji */
	DRIVER( sprcros2a )	/* (c) 1986 GM Shoji */
	DRIVER( pwrflip )	/* (c) 1994 Excellent System */
	DRIVER( gcpinbal )	/* (c) 1994 Excellent System */
	DRIVER( vmetal )	/* (c) 1995 Excellent System? */
	DRIVER( vmetaln )	/* (c) 1995 Excellent System? */
	DRIVER( aquarium )	/* (c) 1996 Excellent System */
	DRIVER( aquariumj )	/* (c) 1996 Excellent System */
	DRIVER( policetr )	/* (c) 1996 P&P Marketing */
	DRIVER( policetr13 )	/* (c) 1996 P&P Marketing */
	DRIVER( policetr11 )	/* (c) 1996 P&P Marketing */
	DRIVER( policetr10 )	/* (c) 1996 P&P Marketing */
	DRIVER( policetr13a )	/* (c) 1996 P&P Marketing */
	DRIVER( policetr13b )	/* (c) 1996 P&P Marketing */
	DRIVER( sshooter )	/* (c) 1998 P&P Marketing */
	DRIVER( sshooter17 )	/* (c) 1998 P&P Marketing */
	DRIVER( sshooter12 )	/* (c) 1998 P&P Marketing */
	DRIVER( sshooter11 )	/* (c) 1998 P&P Marketing */
	DRIVER( pass )		/* (c) 1992 Oksan */
	DRIVER( news )		/* "Virus"??? ((c) 1993 Poby in ROM VIRUS.4) */
	DRIVER( newsa )		/* "Virus"??? ((c) 1993 Poby in ROM VIRUS.4) */
	DRIVER( taxidriv )	/* [1984 Graphic Techno] */
	DRIVER( xyonix )	/* [1989 Philko] */
	DRIVER( gt507uk )	/* (c) 1986 Grayhound Electronics */
	DRIVER( gtsers8 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gt103a1 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsers11 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsers10 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gt103asx )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gt103aa )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gt103ab )	/* (c) 1984 Greyhound Electronics */
	DRIVER( findout )	/* (c) 1987 [Elettronolo] */
	DRIVER( quiz )		/* (c) 1986 Italian bootleg */
	DRIVER( quiz211 )	/* (c) 1986 Italian bootleg */
	DRIVER( gs4002 )	/* (c) 1982 G.E.I. */
	DRIVER( gs4002a )	/* (c) 1982 G.E.I. */
	DRIVER( gepoker )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gepoker2 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gepoker3 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsers1 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsers4 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsers3 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsers2 )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsersa )	/* (c) 1984 Greyhound Electronics */
	DRIVER( gtsersb )	/* (c) 1984 Greyhound Electronics */
	DRIVER( sextriv1 )	/* (c) 1985 Kinky Kit and Game Co. */
	DRIVER( sextriv2 )	/* (c) 1985 Kinky Kit and Game Co. */
	DRIVER( dribling )	/* (c) 1983 Model Racing */
	DRIVER( driblingo )	/* (c) 1983 Olympia */
	DRIVER( imolagp )
	DRIVER( imolagpo )
	DRIVER( ace )		/* [1976 Allied Leisure] */
	DRIVER( clayshoo )	/* [1979 Allied Leisure] */
	DRIVER( micon2 )	/* (c) 1978 SNK */
	DRIVER( smiconk )	/* (c) 1978 SNK */
	DRIVER( pirates )	/* (c) 1994 NIX */
	DRIVER( genix )		/* (c) 199? NIX */
	DRIVER( fitfight )	/* bootleg of Art of Fighting */
	DRIVER( histryma )	/* bootleg of Fighter's History */
	DRIVER( bbprot )
	DRIVER( paraca )
	DRIVER( musclem )
	DRIVER( megaphx )
	DRIVER( hamboy )
	DRIVER( dynabomb )
	DRIVER( legendoh )
	DRIVER( sb2003 )
	DRIVER( hotbody )
	DRIVER( galgame )
	DRIVER( flipjack )
	DRIVER( flower )	/* (c) 1986 Komax */
	DRIVER( flowerjb )	/* bootleg but (c) 1986 Sega/Alpha */
	DRIVER( beaminv )	/* Tekunon Kougyou */
	DRIVER( mcatadv )	/* (c) 1993 Wintechno */
	DRIVER( mcatadvj )	/* (c) 1993 Wintechno */
	DRIVER( catt )		/* (c) 1993 Wintechno */
	DRIVER( nost )		/* (c) 1993 Face */
	DRIVER( nostj )		/* (c) 1993 Face */
	DRIVER( nostk )		/* (c) 1993 Face */
	DRIVER( 4enraya )	/* (c) 1990 IDSA */
	DRIVER( unkpacgc )	/* (c) 1988 <unknown> */
	DRIVER( oneshot )	/* no copyright notice */
	DRIVER( maddonna )	/* (c) 1995 Tuning */
	DRIVER( maddonnab )	/* (c) 1995 Tuning */
	DRIVER( tugboat )	/* (c) 1982 ETM */
	DRIVER( noahsark )	/* (c) 1983 Enter-Tech */
	DRIVER( gotcha )	/* (c) 1997 Dongsung + "presented by Para" */
	DRIVER( ppchamp )	/* (c) 1997 Dongsung + "presented by Para" */
	DRIVER( amerdart )	/* (c) 1989 Ameri Corporation */
	DRIVER( amerdart2 )	/* (c) 1989 Ameri Corporation */
	DRIVER( coolpool )	/* (c) 1992 Catalina Games */
	DRIVER( 9ballsht )	/* (c) 1993 E-Scape EnterMedia + "marketed by Bundra Games" */
	DRIVER( 9ballsht2 )	/* (c) 1993 E-Scape EnterMedia + "marketed by Bundra Games" */
	DRIVER( 9ballsht3 )	/* (c) 1993 E-Scape EnterMedia + "marketed by Bundra Games" */
	DRIVER( 9ballshtc )	/* (c) 1993 E-Scape EnterMedia + "marketed by Bundra Games" */
	DRIVER( gumbo )		/* (c) 1994 Min Corp. */
	DRIVER( mspuzzle )	/* (c) 1994 Min Corp. */
	DRIVER( mspuzzlea )	/* (c) 1994 Min Corp. */
	DRIVER( mspuzzleb )	/* (c) 1994 Min Corp. */
	DRIVER( mspuzzleg )	/* (c) 1994 Min Corp. */
	DRIVER( msbingo )	/* (C) 1994 Min Corp. */
	DRIVER( dblpoint )	/* (c) 1995 Min Corp. */
	DRIVER( dblpointd )	/* bootleg? (c) 1995 Dong Bang Electron */
	DRIVER( hangman )	/* (c) 1984 Status Games */
	DRIVER( trivquiz )	/* (c) 1984 Status Games */
	DRIVER( statriv2 )	/* (c) 1984 Status Games */
	DRIVER( statriv4 )	/* (c) 1985 Status Games */
	DRIVER( sextriv )	/* (c) 1985 Status Games */
	DRIVER( quaquiz2 )	/* (c) 1985 Status Games */
	DRIVER( supertr2 )	/* (c) 1986 Status Games */
	DRIVER( supertr3 )	/* (c) 1986 Status Games */
	DRIVER( tickee )	/* (c) 1994 Raster Elite */
	DRIVER( ghoshunt )	/* (c) 1995? Hanaho Games */
	DRIVER( tutstomb )	/* (c) 199?? Island Design */
	DRIVER( mouseatk )
	DRIVER( rapidfir )
	DRIVER( maletmad )
	DRIVER( crgolf )	/* (c) 1984 Nasco Japan */
	DRIVER( crgolfa )	/* (c) 1984 Nasco Japan */
	DRIVER( crgolfb )	/* (c) 1984 Nasco Japan */
	DRIVER( crgolfc )	/* (c) 1984 Nasco Japan */
	DRIVER( crgolfbt )	/* bootleg */
	DRIVER( crgolfhi )	/* (c) 1984 Nasco Japan */
	DRIVER( truco )		/* (c) 198? Playtronic SRL */
	DRIVER( thedeep )	/* (c) 1987 Woodplace */
	DRIVER( rundeep )	/* (c) 1988 Cream (bootleg?) */
	DRIVER( wallc )		/* (c) 1984 Midcoin */
	DRIVER( wallca )	/* (c) 1984 Midcoin */
	DRIVER( wink )		/* (c) 1985 Midcoin */
	DRIVER( winkob )	/* (c) 1985 Midcoin */
	DRIVER( winko )		/* (c) 1985 Midcoin */
	DRIVER( skyarmy )	/* (c) 1982 Shoei */
	DRIVER( lethalj )	/* (c) 1996 The Game Room */
	DRIVER( eggventr )	/* (c) 1997 The Game Room */
	DRIVER( eggventr7 )	/* (c) 1997 The Game Room */
	DRIVER( eggvntdx )	/* (c) 1997 The Game Room */
	DRIVER( ripribit )	/* (c) 1997 LAI Games */
	DRIVER( cfarm )		/* (c) 1999 LAI Games */
	DRIVER( cclownz )	/* (c) 1999 LAI Games */
	DRIVER( rotaryf )
	DRIVER( sbugger )	/* (c) 1981 Game-A-Tron */
	DRIVER( portrait )	/* (c) 1983 Olympia */
	DRIVER( portraita )	/* (c) 1983 Olympia */
	DRIVER( enigma2 )	/* (c) 1981 Game Plan (Zilec Electronics license) */
	DRIVER( enigma2a )	/* (c) 1984 Zilec Electronics (bootleg?) */
	DRIVER( ltcasino )	/* (c) 1982 Digital Controls Inc */
	DRIVER( mv4in1 )	/* (c) 1983 Entertainment Enterprises */
	DRIVER( ltcasin2 )	/* (c) 1984 Digital Controls Inc */
	DRIVER( ltcasin2b )	/* (c) 1984 Digital Controls Inc */
	DRIVER( coolmini )	/* (c) 1999 SemiCom */
	DRIVER( coolminii )	/* (c) 1999 SemiCom */
	DRIVER( aoh )
	DRIVER( dtfamily )
	DRIVER( jmpbreak )
	DRIVER( jmpbreaka )
	DRIVER( mrdig )
	DRIVER( newxpang )
	DRIVER( newxpanga )
	DRIVER( poosho )
	DRIVER( toyland )
	DRIVER( solitair )	/* (c) 1999 F2 System */
	DRIVER( solitaira )	/* (c) 1999 F2 System */
	DRIVER( wivernwg )	/* (c) 2001 SemiCom */
	DRIVER( wyvernwg )	/* (c) 2001 SemiCom (Game Vision license) */
	DRIVER( wyvernwga )	/* (c) 2001 SemiCom (Game Vision license) */
	DRIVER( luplup )	/* (c) 1999 Omega System */
	DRIVER( luplup29 )	/* (c) 1999 Omega System */
	DRIVER( luplup10 )	/* (c) 1999 Omega System (Adko license) */
	DRIVER( puzlbang )	/* (c) 1999 Omega System */
	DRIVER( puzlbanga )	/* (c) 1999 Omega System */
	DRIVER( suplup )	/* (c) 1999 Omega System */
	DRIVER( gstream )	/* (c) 2002 Oriental Soft Japan */
	DRIVER( x2222 )		/* (c) 2000 Oriental Soft / Promat */
	DRIVER( x2222o )

	DRIVER( mrkicker )
	DRIVER( vamphalf )	/* (c) 1999 Danbi / F2 System */
	DRIVER( vamphalfr1 )	/* (c) 1999 Danbi / F2 System */
	DRIVER( vamphalfk )	/* (c) 1999 Danbi / F2 System */
	DRIVER( misncrft )	/* (c) 2000 Sun */
	DRIVER( misncrfta )	/* (c) 2000 Sun */
	DRIVER( candy )
	DRIVER( hidctch3 )
	DRIVER( hidnc2k )
	DRIVER( ironfort )
	DRIVER( linkypip )
	DRIVER( penfan )
	DRIVER( stealsee )
	DRIVER( crazywar )
	DRIVER( bballoon )
	DRIVER( hapytour )
	DRIVER( hidnctch )	/* (c) 1998 Eolith */
	DRIVER( puzzlekg )	/* (c) 1998 Eolith */
	DRIVER( hidctch2 )	/* (c) 1999 Eolith */
	DRIVER( nhidctch )	/* (c) 1999 Eolith */
	DRIVER( landbrk )	/* (c) 1999 Eolith */
	DRIVER( landbrka )	/* (c) 1999 Eolith */
	DRIVER( raccoon )	/* (c) 1999 Eolith */
	DRIVER( fort2b )	/* (c) 2001 Eolith */
	DRIVER( fort2ba )	/* (c) 2001 Eolith */
	DRIVER( klondkp )	/* (c) 1999 Eolith */
	DRIVER( elfin )	/* (c) 1999 dgPIX Entertainment Inc */
	DRIVER( xfiles )	/* (c) 1999 dgPIX Entertainment Inc */
	DRIVER( xfilesk )	/* (c) 1999 dgPIX Entertainment Inc */
	DRIVER( jumpjump )
	DRIVER( kdynastg )	/* (c) 1999 EZ Graphics */
	DRIVER( fmaniac2p )
	DRIVER( fmaniac3 )	/* (c) 2002 Saero Entertainment */
	DRIVER( promutrv )	/* (c) 1985 Enerdyne Technologies Inc */
	DRIVER( promutrva )	/* (c) 1985 Enerdyne Technologies Inc */
	DRIVER( promutrvb )	/* (c) 1985 Enerdyne Technologies Inc */
	DRIVER( strvmstr )	/* (c) 1986 Enerdyne Technologies Inc */
	DRIVER( dorachan )	/* (c) 1980 Craul Denshi */
	DRIVER( ladyfrog )	/* (c) 1990 Mondial Games */
	DRIVER( toucheme )
	DRIVER( rabbit )	/* (c) 1997 Electronic Arts */
	DRIVER( tmmjprd )	/* (c) 1997 Media / Sonnet */
	DRIVER( malzak )	/* (c) 1980? Kitronix */
	DRIVER( malzak2 )	/* (c) 1980? Kitronix */
	DRIVER( supertnk )	/* (c) 1981 VIDEO GAMES GmbH, W.-GERMANY */
	DRIVER( pitapat )
	DRIVER( silvmil )
	DRIVER( puzzlove )
	DRIVER( puzzlovek )
	DRIVER( crospang )	/* (c) 1998 F2 System */
	DRIVER( funybubl )	/* (c) 1999 Comad Industries */
	DRIVER( funybublc )	/* (c) 1999 Comad */
	DRIVER( dcheese )	/* (c) 1993 HAR */
	DRIVER( lottof2 )	/* (c) 1993 HAR */
	DRIVER( cecmatch )
	DRIVER( fredmem )	/* (c) 1993 HAR */
	DRIVER( f15se )		/* (c) 1991 Microprose */
	DRIVER( f15se21 )	/* (c) 1991 Microprose */
	DRIVER( botss )		/* (c) 1992 Microprose */
	DRIVER( botss11 )	/* (c) 1992 Microprose */
	DRIVER( tankbatl )	/* (c) 1992 Microprose */
	DRIVER( stankatk )	/* (c) 1992 Microprose */
	DRIVER( dynadice )	/* ? */
	DRIVER( ssingles )	/* Yachiyo? */
	DRIVER( tcl )		/* (c) 1995 Uniwang */

	/* Multi Amenity Cassette System */
	DRIVER( macsbios )
	DRIVER( kisekaem )	/* (c) 1995 I'Max */
	DRIVER( kisekaeh )	/* (c) 1995 I'Max */
	DRIVER( cultname )	/* (c) 1995 I'Max */
	DRIVER( yuka )		/* (c) 1999 Yubis */
	DRIVER( yujan )		/* (C) 1999 Yubis */

	DRIVER( onetwo )	/* (c) 1997 Barko */
	DRIVER( 1945kiii )	/* (c) 2000 Oriental */
	DRIVER( slspirit )	/* (c) 1999 Promat */
        DRIVER( flagrall )      /* (c) 1996 Promat? */
	DRIVER( 3x3puzzl )	/* (c) 1998 Ace Enterprise */
	DRIVER( 3x3puzzla )	/* (c) 1998 Ace Enterprise */
	DRIVER( casanova )	/* (c) 199? Promat */
	DRIVER( witch )		/* (c) 1992 Sega / Vic Tokai / Excellent Systems */
	DRIVER( witchb )	/* (c) 1992 Vic Tokai / Excellent Systems */
	DRIVER( witchs )	/* (c) 1992 Sega / Vic Tokai / Excellent Systems */
	DRIVER( witchstar )	/* (c) 1994 Fovis Korea */
	DRIVER( pbchmp95 )	/* (c) 1995 Veltmeijer Automaten */
	DRIVER( cardline )	/* (c) 199? Veltmeijer */
	DRIVER( katori )	/* (c) 2005 Amuzy Corporation */
	DRIVER( shpchamp )	/* (c) 2008 Amuzy Corporation */
	DRIVER( blackt96 )
	DRIVER( popobear )
	DRIVER( bmcbowl )	/* (c) 1994 BMC */
	DRIVER( pitboss )	/* (c) 1983 Merit */
	DRIVER( pitbossps )	/* (c) 1983 Merit */
	DRIVER( trvwz )		/* (c) 1985 Merit */
	DRIVER( trvwza )	/* (c) 1985 Merit */
	DRIVER( trvwzb )	/* (c) 1985 Merit */
	DRIVER( trvwzs )	/* (c) 1985 Merit */
	DRIVER( trvwzv )	/* (c) 1985 Merit */
	DRIVER( trvwz2 )	/* (c) 1985 Merit */
	DRIVER( trvwz4 )	/* (c) 1985 Merit */
	DRIVER( trvwz4v )	/* (c) 1985 Merit */
	DRIVER( tictac )	/* (c) 1985 Merit */
	DRIVER( tictaca )	/* (c) 1985 Merit */
	DRIVER( phrcraze )	/* (c) 1986 Merit */
	DRIVER( phrcrazeb )	/* (c) 1986 Merit */
	DRIVER( phrcrazev )	/* (c) 1986 Merit */
	DRIVER( matchem )	/* (c) 1986 Merit */
	DRIVER( couple )	/* (c) 1988 bootleg */
	DRIVER( couplep )	/* (c) 1988 bootleg */
	DRIVER( couplei )	/* (c) 1988 bootleg */
	DRIVER( suprgolf )	/* (c) 1989 Nasco */
	DRIVER( suprgolfj )	/* (c) 1989 Nasco */
	DRIVER( himesiki )	/* (c) 1989 Hi-Soft */
	DRIVER( androidp )	/* (c) 1987 Nasco */
	DRIVER( androidpo )	/* (c) 198? Nasco */
	DRIVER( hotblock )	/* (c) 1993 Nics? / Nix? */
	DRIVER( pntnpuzl )	/* Century? */
	DRIVER( trucocl )	/* (c) 1991 Miky SRL */
	DRIVER( ertictac )	/* (c) 1990 Sisteme */
	DRIVER( poizone )	/* (c) 1991 Eterna */
	DRIVER( ssfindo )	/* (c) 1999 Icarus */
	DRIVER( ppcar )		/* (c) 1999 Icarus */
	DRIVER( dambustruk )	/* (c) 19?? GAT */
	DRIVER( dambustr )
	DRIVER( gunpey )	/* (c) 2000 Banpresto */
	DRIVER( spaceg )	/* (c) 1979 Omori Electric Co., Ltd. */
	DRIVER( mdrawpkr )	/* (c) 19?? */
	DRIVER( laserbas )	/* (c) 1981 Amstar/HOEI */
	DRIVER( laserbasa )	/* (c) 1981 Amstar/HOEI */
	DRIVER( futflash )	/* (c) 1980 Hoei */
	DRIVER( turbosub )
	DRIVER( turbosubc5 )
	DRIVER( turbosubc5s )
	DRIVER( turbosubc6 )
	DRIVER( turbosubc7 )
	DRIVER( turbosubc8 )
	DRIVER( turbosubb8 )
	DRIVER( pipeline )	/* (c) 1990 Daehyun Electronics */
	DRIVER( ttchamp )
	DRIVER( ttchampa )
	DRIVER( cybertnk )	/* (c) 1988 Coreland */
	DRIVER( pkscram )	/* (c) 1993 Cosmo Electronics Corporation */
	DRIVER( jollycrd )	/* (c) 1985 TAB-Austria */
	DRIVER( jolyccrb )	/* (c) 1993 Soft Design */
	DRIVER( jolycdit )	/* 199? bootleg? */
	DRIVER( jolycdab )	/* (c) 1990 Inter Games */
	DRIVER( filetto )	/* (c) 1990 Novarmatic */
	DRIVER( tetriskr )	/* (c) 1988? bootleg */
	DRIVER( bonuscrd )	/* (c) 1986 Fun World */
	DRIVER( bigdeal )	/* (c) 1986 Fun World */
	DRIVER( bigdealb )	/* (c) 1986 Fun World */
	DRIVER( cuoreuno )	/* (c) 1997 bootleg? */
	DRIVER( elephfam )	/* (c) 1997 bootleg? */
	DRIVER( royalcrd )	/* (c) 1991 TAB-Austria */
	DRIVER( royalcrdd )	/* (c) 1991 TAB-Austria */
	DRIVER( royalcrde )	/* (c) 1991 TAB-Austria */
	DRIVER( magicrd2 )	/* (c) 1996 Impera */
	DRIVER( vroulet )	/* (c) 1989 World Game */
	DRIVER( rcasino )	/* (c) 1984 Dyna Electronics */
	DRIVER( smotor )
	DRIVER( pokerout )
	DRIVER( ampoker2 )	/* (c) 198? Novomatic */
	DRIVER( ampkr2b3 )	/* (c) 198? Novomatic */
	DRIVER( ampkr2b2 )	/* (c) 198? Novomatic */
	DRIVER( pkrdewin )	/* (c) 198? Novomatic */
	DRIVER( lucky8 )	/* (c) 1989 Falcon */
	DRIVER( comg239 )	/* (c) 1985 Casino Electronics Inc. */
	DRIVER( attckufo )	/* (c) 1980 Ryoto Electric Co. */
	DRIVER( fortecrd )
	DRIVER( fortecrde )
	DRIVER( jackpool )	/* (c) 1997 Electronic Projects */
	DRIVER( murogem )	/* ??? */
	DRIVER( quizmstr )	/* (c) 1985 Coinmaster */
	DRIVER( trailblz )	/* (c) 1987 Coinmaster */
	DRIVER( supnudg2 )	/* (c) 1989 Coinmaster */
	DRIVER( egghunt )	/* (c) 1995 Invi Image */
	DRIVER( magic10 )	/* (c) 1995 A.W.P. Games */
	DRIVER( magic10b )	/* (c) 1995 A.W.P. Games */
	DRIVER( magic102 )	/* (c) 1997 ABM Games */
	DRIVER( dwarfd )	/* (c) 198? Electro-Sports */
	DRIVER( trvquest )	/* (c) 1984 Sunn / Techstar */
	DRIVER( wheelfir )	/* (c) 199? TCH */
	DRIVER( pwball )	/* (c) 199? TCH */
	DRIVER( littlerb )	/* (c) 1994 TCH */
	DRIVER( rltennis )	/* (c) 1993 TCH */
	DRIVER( rltennisa )	/* (c) 1993 TCH */
	DRIVER( tattack )	/* (c) 198? Shonan */
	DRIVER( mosaicf2 )	/* (c) 1999 F2 System */
	DRIVER( rbmk )		/* (c) 1995 GMS */
	DRIVER( go2000 )	/* (c) 2000 SA */
	DRIVER( mirax )		/* (c) 1985 Current Technologies */
	DRIVER( lastfght )	/* (c) 2000 Subsino */
	DRIVER( wtrnymph )	/* (c) 1996 Subsino */
	DRIVER( blushark )	/* (c) 199? hack? */
	DRIVER( sliver )	/* (c) 1996 Hollow Corp */
	DRIVER( intrscti )	/* ???? */
	DRIVER( istreb )	/* (c) 198? Terminal */
	DRIVER( konek )		/* (c) 198? Terminal */
	DRIVER( sosterm )	/* (c) 198? Terminal */
	DRIVER( koroleva )	/* (c) 198? Terminal */
	DRIVER( bilyard )	/* (c) 198? Terminal */
	DRIVER( gorodki )	/* (c) 198? Terminal */
	DRIVER( kot )		/* (c) 198? Terminal */

	DRIVER( bazooka )       /* (c) 1976 Project Support Engineering */
	DRIVER( bazookabr )     /* (c) 1977 Taito do Brasil */

	/* EFO / Cedar Magnet System */
	DRIVER( cedmag )
	DRIVER( mag_boob )
	DRIVER( mag_boobcc )
	DRIVER( mag_burn )
	DRIVER( mag_coco )
	DRIVER( mag_day )
	DRIVER( mag_ddrg )
	DRIVER( mag_ddrgdd )
	DRIVER( mag_dodg )
	DRIVER( mag_drac )
	DRIVER( mag_exzi )
	DRIVER( mag_exzi2 )
	DRIVER( mag_fsha )
	DRIVER( mag_pdak )
	DRIVER( mag_scon )
	DRIVER( mag_sconcc )
	DRIVER( mag_sconce )
	DRIVER( mag_time )
	DRIVER( mag_war )
	DRIVER( mag_wara )
	DRIVER( mag_wwar )
	DRIVER( mag_xain )

	DRIVER( efdt )
	DRIVER( dominob )
	DRIVER( discoboy )
	DRIVER( gemcrush )
	DRIVER( cocoloco )

	DRIVER( kuzmich )

	/* Cidelsa */
	DRIVER( destryer )
	DRIVER( altair )
	DRIVER( altair2 )
	DRIVER( draco )

	/* SSD Company XaviX 2000 TV games */
	DRIVER( epo_ebox )	/* (c) 2002 Epoch / SSD Company LTD */
	DRIVER( epo_bowl )	/* (c) 2002 Epoch / SSD Company LTD */
	DRIVER( epo_golf )	/* (c) 2003 Epoch / SSD Company LTD */
	DRIVER( epo_hamc )	/* (c) 2002 Epoch / SSD Company LTD */
	DRIVER( epo_mini )	/* (c) 2003 Epoch / SSD Company LTD */
	DRIVER( epo_es2j )	/* (c) 2006 Epoch / SSD Company LTD */
	DRIVER( duelmast )	/* (c) 2003 Takara / SSD Company LTD */
	DRIVER( epo_sdb )	/* (c) 2004 Epoch / SSD Company LTD */
	DRIVER( ttv_sw )	/* (c) 2005 Tiger / SSD Company LTD */
	DRIVER( ttv_swj )	/* (c) 2005 Tomy / SSD Company LTD */
	DRIVER( ttv_lotr )	/* (c) 2005 Tiger / SSD Company LTD */
	DRIVER( ttv_mx )	/* (c) 2005 Tiger / SSD Company LTD */
	DRIVER( tom_jump )	/* (c) 2005 Tomy / SSD Company LTD */
	DRIVER( drgqst )	/* (c) 2003 Square Enix / SSD Company LTD */
	DRIVER( tak_chq )	/* (c) 2003 Takara / SSD Company LTD */
	DRIVER( ban_onep )	/* (c) 2004 Bandai / SSD Company LTD */
	DRIVER( ban_omt )	/* (c) 2005 Bandai / SSD Company LTD */
	DRIVER( tom_dpgm )	/* (c) 2004 Tomy / SSD Company LTD */


/* Standalone firmware providers (not runnable machines). */
	DRIVER( sente6vb )
	DRIVER( midssio )
	DRIVER( t5182 )
	DRIVER( cchip )
	DRIVER( namcoc65 )
	DRIVER( namcoc67 )
	DRIVER( namcoc68 )
	DRIVER( namcoc69 )
	DRIVER( namcoc71 )
	DRIVER( namcoc74 )
	DRIVER( namcoc75 )
	DRIVER( s_smp )
	DRIVER( m1comm )
	DRIVER( v4bios )
	DRIVER( sns_dsp1bleg )
	DRIVER( saa5050 )

	DRIVER( calcune )

	/* Photon System */
	DRIVER( phtetris )
	DRIVER( phpython )
	DRIVER( phklad )

	/* Photon IK-3 System */
	DRIVER( kok )
	DRIVER( black )
	DRIVER( brod )

	DRIVER( stuntair )
	DRIVER( vampire )	/* (c) 1983 Entertainment Enterprises */

	/* United Amusements PC Engine */
	DRIVER( blazlaz )
	DRIVER( keith )
	DRIVER( aliencr )
	DRIVER( paclandp )

	DRIVER( systemy2 )
	DRIVER( kof2002um )
	DRIVER( kof2002umj )
	DRIVER( higurashi )

	/* Cubo CD32 */
	DRIVER( cubo )
	DRIVER( cndypuzl )
	DRIVER( haremchl )
	DRIVER( lsrquiz )
	DRIVER( lsrquizg )
	DRIVER( lsrquiz2i )
	DRIVER( lasstixx )
	DRIVER( mgnumber )
	DRIVER( mgprem11 )
	DRIVER( eldoralg )
	DRIVER( odeontw )
	DRIVER( odeontw2 )

	/* BS Electronics */
	DRIVER( carrera )
	DRIVER( bsebman )

	/* ACL Manufacturing */
	DRIVER( kingpin )
	DRIVER( maxideal )
	DRIVER( dealracl )

	/* Golden Poker hardware */
	DRIVER( smb_be4k )
	DRIVER( phnxjokr )
	DRIVER( touksysp )
	DRIVER( jokerush )

	/* Gaelco PowerVR 250 */
	DRIVER( atvtrack )
	DRIVER( atvtracka )
	DRIVER( gfootbal )
	DRIVER( smashdrv )
	DRIVER( smashdrvb )
	DRIVER( smashdrvs )

	/* American Laser Games 3DO */
	DRIVER( alg3do )
	DRIVER( orbatak )
	DRIVER( sht3do )
	DRIVER( md23do )
	DRIVER( crime3do )

#endif	/* DRIVER_RECURSIVE */
