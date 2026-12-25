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

// The texts of the halls of fame of Episode 2, in German. The words in braces are filled in by
// hof_lib.php: {workers} and {work} from 'workers', {CITY}, {of_city} and {in_city} from
// 'cities', {ISLAND}, {island} and {act} from 'acts'.

return array(
	'title' => 'Ruhmessäule - Episode II : Der Wohnsitz der Götter',
	'nothing' => 'Hier ist noch nichts verzeichnet.',
	'pages' => array(
		'site' => 'BAUSTELLE',
		'craft' => 'HANDWERK',
		'harvest' => 'ROHSTOFFABBAU',
		'fight' => 'KAMPF',
	),
	'rankings' => array(
		'total' => 'GESAMT',
		'faction' => 'FRAKTION',
		'site' => 'BAUSTELLE',
		'act' => 'ETAPPE',
	),
	'columns' => array(
		'position' => 'PLATZ',
		'name' => 'NAME',
		'faction' => 'FRAKTION',
		'score' => 'PUNKTE',
	),
	'heading' => array(
		'craft' => 'RANGLISTE HANDWERK',
		'harvest' => 'RANGLISTE ROHSTOFFABBAU',
		'fight' => 'RANGLISTE KAMPF',
	),
	'players' => array(
		'craft' => 'RANGLISTE DER HANDWERKER',
		'harvest' => 'RANGLISTE ROHSTOFFABBAU',
		'fight' => 'RANGLISTE DER KÄMPFER',
	),
	'guilds' => 'RANGLISTE DER GILDEN',
	'sites' => array(
		'kami' => array(
			'progress' => 'Bau des Heiligtumes :',
			'parts' => array(
				'Wurzel :',
				'Stamm :',
				'Fasern :',
				'Rinde :',
				'Blatt :',
				'Blume :',
				'Symbol :',
				'Herz :',
			),
			'names' => array(
				'fyros' => 'Kamisten-Heiligtum von Pyr',
				'matis' => 'Kamisten-Heiligtum von Yrkanis',
				'tryker' => 'Kamisten-Heiligtum von Fairhaven',
				'zorai' => 'Kamisten-Heiligtum von Zora',
			),
		),
		'karavan' => array(
			'progress' => 'Bau des Tempels :',
			'parts' => array(
				'Sockel :',
				'Säule :',
				'Dachstuhl :',
				'Mauern :',
				'Verkleidung :',
				'Ornament :',
				'Statue :',
				'Rechtssäule :',
			),
			'names' => array(
				'fyros' => 'Karavan-Tempel von Pyr',
				'matis' => 'Karavan-Tempel von Yrkanis',
				'tryker' => 'Karavan-Tempel von Fairhaven',
				'zorai' => 'Karavan-Tempel von Zora',
			),
		),
	),
	'workers' => array(
		'craft' => array(
			'{workers}' => 'Handwerker',
			'{work}' => 'Handwerks',
		),
		'harvest' => array(
			'{workers}' => 'Rohstoffabbauer',
			'{work}' => 'Rohstoffabbau',
		),
		'fight' => array(
			'{workers}' => 'Kämpfer',
			'{work}' => 'Kämpfer',
		),
	),
	'cities' => array(
		'fyros' => array(
			'{CITY}' => 'VON PYR',
			'{of_city}' => 'von Pyr',
			'{in_city}' => 'in Pyr',
		),
		'matis' => array(
			'{CITY}' => 'VON YRKANIS',
			'{of_city}' => 'von Yrkanis',
			'{in_city}' => 'in Yrkanis',
		),
		'tryker' => array(
			'{CITY}' => 'VON FAIRHAVEN',
			'{of_city}' => 'von Fairhaven',
			'{in_city}' => 'in Fairhaven',
		),
		'zorai' => array(
			'{CITY}' => 'VON ZORA',
			'{of_city}' => 'von Zora',
			'{in_city}' => 'in Zora',
		),
	),
	'acts' => array(
		1 => array(
			'{ISLAND}' => 'DIE DÜNEN VON AELIUS',
			'{island}' => 'den Dünen von Aelius',
			'{act}' => 'I',
		),
		2 => array(
			'{ISLAND}' => 'DER SEE VON OLKERN',
			'{island}' => 'dem See von Olkern',
			'{act}' => 'II',
		),
		3 => array(
			'{ISLAND}' => 'DER WALD VON ALMATI',
			'{island}' => 'dem Wald von Almati',
			'{act}' => 'III',
		),
	),
	'ranking_texts' => array(
		'total' => array(
			'kami' => array(
				'title' => 'DER WOHNSITZ DER GÖTTER',
				'players' => 'Die großen {workers}',
				'players_text' => 'Rangliste der zehn besten {workers} von Atys, welche am Bau der Monumente der Götter beteiligt waren.',
				'guilds' => 'Die großen {work}gilden',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden von Atys, welche am Bau der Monumente der Götter beteiligt waren.',
			),
			'karavan' => array(
				'title' => 'DER WOHNSITZ DER GÖTTER',
				'players' => 'Die großen {workers}',
				'players_text' => 'Rangliste der zehn besten {workers} von Atys, welche am Bau der Monumente der Götter beteiligt waren.',
				'guilds' => 'Die großen {work}gilden',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden von Atys, welche am Bau der Monumente der Götter beteiligt waren.',
			),
		),
		'faction' => array(
			'kami' => array(
				'title' => 'DER WOHNSITZ DER GÖTTER',
				'players' => 'Die großen {workers} von Ma-Duk',
				'players_text' => 'Rangliste der zehn besten {workers} der Kami, welche am Bau des Heiligtumes von Ma-Duk beteiligt waren.',
				'guilds' => 'Die großen {work}gilden von Ma-Duk',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden der Kami, welche am Bau des Heiligtumes von Ma-Duk beteiligt waren.',
			),
			'karavan' => array(
				'title' => 'DER WOHNSITZ DER GÖTTER',
				'players' => 'Die großen {workers} von Jena',
				'players_text' => 'Rangliste der zehn besten {workers} der Karavan, welche am Bau des Tempels von Jena beteiligt waren.',
				'guilds' => 'Die großen {work}gilden von Jena',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden der Karavan, welche am Bau des Tempels von Jena beteiligt waren.',
			),
		),
		'site' => array(
			'kami' => array(
				'title' => 'DAS KAMISTEN-HEILIGTUM {CITY}',
				'players' => 'Die großen {workers} der Kami {of_city}',
				'players_text' => 'Rangliste der zehn besten {workers} der Kami, welche am Bau des Heiligtumes von Ma-Duk {in_city} beteiligt waren.',
				'guilds' => 'Die großen {work}gilden der Kami {of_city}',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden der Kami, welche am Bau des Heiligtumes von Ma-Duk {in_city} beteiligt waren.',
			),
			'karavan' => array(
				'title' => 'DER KARAVAN-TEMPEL {CITY}',
				'players' => 'Die großen {workers} der Karavan {of_city}',
				'players_text' => 'Rangliste der zehn besten {workers} der Karavan, welche am Bau des Tempels von Jena {in_city} beteiligt waren.',
				'guilds' => 'Die großen {work}gilden der Karavan {of_city}',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden der Karavan, welche am Bau des Tempels von Jena {in_city} beteiligt waren.',
			),
		),
		'act' => array(
			'kami' => array(
				'title' => '{ISLAND}',
				'players' => 'Die großen {workers} der Kami {of_city}, die in {island} gearbeitet haben',
				'players_text' => 'Rangliste der zehn besten {workers} der Kami, welche bei Etappe {act} für den Bau von Ma-Duks Heiligtum {in_city} gearbeitet haben.',
				'guilds' => 'Die großen {work}gilden der Kami {in_city}, die in {island} gearbeitet haben',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden der Kami, welche bei Etappe {act} für den Bau von Ma-Duks Heiligtum {in_city} gearbeitet haben.',
			),
			'karavan' => array(
				'title' => '{ISLAND}',
				'players' => 'Die großen {workers} der Karavan {of_city}, die in {island} gearbeitet haben',
				'players_text' => 'Rangliste der zehn besten {workers} der Karavan, welche bei Etappe {act} für den Bau des Tempels von Jena {in_city} gearbeitet haben.',
				'guilds' => 'Die großen {work}gilden der Karavan {in_city}, die in {island} gearbeitet haben',
				'guilds_text' => 'Rangliste der zehn besten {work}gilden der Karavan, welche bei Etappe {act} für den Bau des Tempels von Jena {in_city} gearbeitet haben.',
			),
		),
	),
);
