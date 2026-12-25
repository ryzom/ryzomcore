<?php

// Ryzom Core - MMORPG Framework <http://ryzom.dev/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

// The texts of the halls of fame of Episode 2, in English. The words in braces are filled in by
// hof_lib.php: {workers} and {work} from 'workers', {CITY}, {of_city} and {in_city} from
// 'cities', {ISLAND}, {island} and {act} from 'acts'.

return array(
	'title' => 'Stele of Valor - Episode II : The Houses of the Gods',
	'nothing' => 'Nothing has been recorded here yet.',
	'pages' => array(
		'site' => 'SITE',
		'craft' => 'CRAFT',
		'harvest' => 'HARVEST',
		'fight' => 'FIGHT',
	),
	'rankings' => array(
		'total' => 'TOTAL',
		'faction' => 'FACTION',
		'site' => 'SITE',
		'act' => 'ACTE',
	),
	'columns' => array(
		'position' => 'POSITION',
		'name' => 'NAME',
		'faction' => 'FACTION',
		'score' => 'SCORE',
	),
	'heading' => array(
		'craft' => 'CRAFT RANKING',
		'harvest' => 'HARVEST RANKING',
		'fight' => 'FIGHT RANKING',
	),
	'players' => array(
		'craft' => 'RANKING OF THE CRAFTERS',
		'harvest' => 'RANKING OF THE HARVESTERS',
		'fight' => 'RANKING OF THE FIGHTERS',
	),
	'guilds' => 'RANKING OF THE GUILDS',
	'sites' => array(
		'kami' => array(
			'progress' => 'Construction of the Sanctuary :',
			'parts' => array(
				'Root :',
				'Trunk :',
				'Fiber :',
				'Bark :',
				'Leaf :',
				'Flower :',
				'Symbol :',
				'Core :',
			),
			'names' => array(
				'fyros' => 'Kamist Sanctuary of Pyr',
				'matis' => 'Kamist Sanctuary of Yrkanis',
				'tryker' => 'Kamist Sanctuary of Fairhaven',
				'zorai' => 'Kamist Sanctuary of Zora',
			),
		),
		'karavan' => array(
			'progress' => 'Construction of the temple :',
			'parts' => array(
				'Pedastal :',
				'Column :',
				'Attic :',
				'Wall :',
				'Cover :',
				'Ornament :',
				'Statue :',
				'Column of Justice :',
			),
			'names' => array(
				'fyros' => 'Karavaneer Temple of Pyr',
				'matis' => 'Karavaneer Temple of Yrkanis',
				'tryker' => 'Karavaneer Temple of Fairhaven',
				'zorai' => 'Karavaneer Temple of Zora',
			),
		),
	),
	'workers' => array(
		'craft' => array(
			'{workers}' => 'crafters',
			'{work}' => 'crafter',
		),
		'harvest' => array(
			'{workers}' => 'harvesters',
			'{work}' => 'harvester',
		),
		'fight' => array(
			'{workers}' => 'fighters',
			'{work}' => 'fighter',
		),
	),
	'cities' => array(
		'fyros' => array(
			'{CITY}' => 'OF PYR',
			'{of_city}' => 'of Pyr',
			'{in_city}' => 'in Pyr',
		),
		'matis' => array(
			'{CITY}' => 'OF YRKANIS',
			'{of_city}' => 'of Yrkanis',
			'{in_city}' => 'in Yrkanis',
		),
		'tryker' => array(
			'{CITY}' => 'OF FAIRHAVEN',
			'{of_city}' => 'of Fairhaven',
			'{in_city}' => 'in Fairhaven',
		),
		'zorai' => array(
			'{CITY}' => 'OF ZORA',
			'{of_city}' => 'of Zora',
			'{in_city}' => 'in Zora',
		),
	),
	'acts' => array(
		1 => array(
			'{ISLAND}' => 'THE DUNES OF AELIUS',
			'{island}' => 'the dunes of Aelius',
			'{act}' => 'Ist',
		),
		2 => array(
			'{ISLAND}' => 'THE LAKE OF OLKERN',
			'{island}' => 'the lake of Olkern',
			'{act}' => 'IInd',
		),
		3 => array(
			'{ISLAND}' => 'THE WOODS OF ALMATI',
			'{island}' => 'the woods of Almati',
			'{act}' => 'IIIrd',
		),
	),
	'ranking_texts' => array(
		'total' => array(
			'kami' => array(
				'title' => 'THE HOUSES OF THE GODS',
				'players' => 'The great {workers}',
				'players_text' => 'Ranking of the ten best {workers} of Atys who participated in the construction of the gods\' monuments.',
				'guilds' => 'The great guilds of {workers}',
				'guilds_text' => 'Ranking of the ten best {workers} guilds of Atys who participated in the construction of the gods\' monuments.',
			),
			'karavan' => array(
				'title' => 'THE HOUSES OF THE GODS',
				'players' => 'The great {workers}',
				'players_text' => 'Ranking of the ten best {workers} of Atys who participated in the construction of the gods\' monuments.',
				'guilds' => 'The great guilds of {workers}',
				'guilds_text' => 'Ranking of the ten best {workers} guilds of Atys who participated in the construction of the gods\' monuments.',
			),
		),
		'faction' => array(
			'kami' => array(
				'title' => 'THE HOUSES OF THE GODS',
				'players' => 'The great {workers} of Ma-Duk',
				'players_text' => 'Ranking of the ten best kamist {workers} who participated in the construction of the sanctuaries of Ma-Duk.',
				'guilds' => 'The great {workers} guilds of Ma-Duk',
				'guilds_text' => 'Ranking of the ten best kamist {workers} guilds who participated in the construction of the sanctuaries of Ma-Duk.',
			),
			'karavan' => array(
				'title' => 'THE HOUSES OF THE GODS',
				'players' => 'The great {workers} of Jena',
				'players_text' => 'Ranking of the ten best karavaneer {workers} who participated in the construction of the temples of Jena.',
				'guilds' => 'The great {workers} guilds of Jena',
				'guilds_text' => 'Ranking of the ten best karavaneer {workers} guilds who participated in the construction of the temples of Jena.',
			),
		),
		'site' => array(
			'kami' => array(
				'title' => 'THE KAMIST SANCTUARY {CITY}',
				'players' => 'The great kamist {workers} {of_city}',
				'players_text' => 'Ranking of the ten best kamist {workers} who participated in the construction of the sanctuary of Ma-Duk {in_city}.',
				'guilds' => 'The great kamist {workers} guilds {of_city}',
				'guilds_text' => 'Ranking of the ten best kamist {work} guilds who participated in the construction of the sanctuary of Ma-Duk {in_city}.',
			),
			'karavan' => array(
				'title' => 'THE KARAVANEER TEMPLE {CITY}',
				'players' => 'The great karavaneer {workers} {of_city}',
				'players_text' => 'Ranking of the ten best karavaneer {workers} who participated in the construction of the temple of Jena {in_city}.',
				'guilds' => 'The great karavaneer {workers} guilds {of_city}',
				'guilds_text' => 'Ranking of the ten best karavanner {work} guilds who participated in the construction of the temple of Jena {in_city}.',
			),
		),
		'act' => array(
			'kami' => array(
				'title' => '{ISLAND}',
				'players' => 'The great Kamist {workers} {of_city} who worked in {island}',
				'players_text' => 'Ranking of the ten best kamist {workers} who participated in the construction of the sanctuary of Ma-Duk {in_city} during the {act} act.',
				'guilds' => 'The great kamist {work} guilds {in_city} who worked in {island}',
				'guilds_text' => 'Ranking of the ten best kamist {work} guilds who participated in the construction of the sanctuary of Ma-Duk {in_city} during the {act} act.',
			),
			'karavan' => array(
				'title' => '{ISLAND}',
				'players' => 'The great karavanner {workers} {of_city} who worked in {island}',
				'players_text' => 'Ranking of the ten best karavaneer {workers} who participated in the construction of the temple of Jena {in_city} during the {act} act.',
				'guilds' => 'The great karavaneer {work} guilds {in_city} who worked in {island}',
				'guilds_text' => 'Ranking of the ten best karavaneer {work} guilds who participated in the construction of the temple of Jena {in_city} during the {act} act.',
			),
		),
	),
);
