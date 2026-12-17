# Town names
Current rules: [World generation](../systems/world-generation.md). This page records how they were decided.

Status (2026-11-19): on peeps (2d70886, 6a126d2), with the Málaga shapes added (Bena-, sibling, abstract, hyphen,
seaside). Peep personal names stay Spanish in both Bugos styles (user closed it 2026-11-11). Goal (user): towns named
with birds and bugs on a Spanish structure (geography,
saints, church), shown in Spanish or English, as in "Valle de las Gaviotas" and "Seagull Valley", or "Santa Cruz del
Grillo" and "Holy Cross of the Cricket". The pattern is in Decided at the end, the study before it.

## How names work now

- The world generation window has a Town names dropdown: 21 built-in generators in `jgrpp/src/townname.cpp` (tables in
  `table/townname.h`), plus any NewGRF town name sets (Action F). The user's `openttd.cfg` has `town_name = american`,
  which is "English (Additional)": prefixes Great, Little, New, Fort, St., Old, English syllables (Pen-, Lough-, Stam-),
  endings like -ville, -ton, -bury and tails like Springs, Falls, City. That is why the names sound English.
- "Latin-American" picks from 86 real city names. "Catalan" is the only generator that composes a Spanish-style name:
  a third real names, else saint or place prefix ("Sant Joan de "), a masculine or feminine word pair, and sometimes
  a river tail ("de Llobregat").
- The style is fixed at world creation. Each town keeps `townnametype` and a 32-bit `townnameparts` seed, and the name
  string is rebuilt from the seed on display (cached in `Town::cached_name`), so a generator can change its output
  for every town at once.
- `VerifyTownName` rejects names of 32 characters or more and duplicates, and `GenerateTownName` retries. It runs in
  game state: `CmdFoundTown`, and our hamlets in `peeps/peep_town.cpp` `TryFoundHamlet`. A name that depends on a
  player's language must check length and uniqueness in every language, or clients desync.
- NewGRF name parts are fixed strings with no language variants, so one seed giving a Spanish and an English name
  needs engine code: a new generator in `townname.cpp`, beside the Catalan one.

## Study: every municipality in Spain

Source: the GeoNames Spain dump, 2026-11-10. 8,124 municipalities (ADM3, the whole country, Canaries included) and
26,143 distinct names of smaller places. Language area by region: Castilian (all regions not listed), Catalan
(Catalonia, Valencia, Balearics), Galician, Basque (Basque Country and Navarre, which is mixed), Canary.

| Area | Towns | One word | Saint first | Head + de + tail |
|---|---|---|---|---|
| Castilian | 5,644 | 52% | 4% | 39% |
| Catalan | 1,556 | 59% | 9% | 31% |
| Galician | 313 | 68% | 2% | 17% |
| Basque | 523 | 89% | 1% | 3% |
| Canary | 88 | 52% | 16% | 31% |

### Castilian shapes

- One word, half of all towns. Fused heads: Villa- 146 (Villarrobledo), Valde- 79 (Valdepeñas, "valley of rocks"),
  Torre- 45, Fuen-/Fuente- 44 (Fuenlabrada), Castro-/Castil- 39, Nava- 36, Mon-/Monte- 30, Canta- 12. Arabic layer:
  Al- (Alcalá, Almería), Guad- (river), Bena-/Beni- ("sons of"). Endings: -illa/-illo (small, 161), -ejo/-eja (56),
  -uela/-uelo (small), and -ar/-al/-era/-ares, "place where X abounds" (Palomar, Colmenar, Grajal, Perdiguera).
- Head + de + tail, 39%. Joiners: de 1,300, del 427, de la 355, de los 86, de las 49. A bare "de" tail is almost
  always a proper name: rivers (de Duero 22, de Tajo 13, de Tormes 12, de Ebro 11, de Henares 8), districts (de Campos
  48, de Bureba 15, de Cameros 15) or an order (de Calatrava 19). Article tails are common nouns: de la Sierra 65,
  del Campo 32, del Río 28, del Rey 24, de la Vega 23, del Valle 19, de la Frontera 15, del Monte 15, del Castillo 12,
  del Páramo 12, de los Montes 12, del Puerto 10, del Pinar 10, de los Caballeros 9.
- Heads before the joiner: Villanueva 62, Puebla 34, Villar 30, Valle 26, Fuente/Fuentes 26, Casas 20, Torre 15,
  Valverde 14, Vega 12, Alcalá 12, Navas 12, Villalba 12, Fresno 12, Aldeanueva 11, Castrillo 11, Quintanilla 11,
  Campillo 10, Torrecilla 10, Palacios 9, Cuevas 8.
- Qualifier at the end: de Arriba 23, de Abajo 22, Real 17, Mayor 7, Alto/Alta, Bajo/Baja, Viejo/Vieja, Nuevo/Nueva
  (Colmenar Viejo, Ciudad Real).
- Saints, 4% (16% in the Canaries): Santa María 25, Santa Cruz 20, San Martín 17, San Pedro 14, San Miguel 11, San Juan
  9, San Esteban 8, Santibáñez (fused "San Juan") 8, San Vicente 7, San Cristóbal 7, San Bartolomé 5, Santo Domingo 4,
  Santa Marta 4. A saint is nearly always followed by "de <place>": Santa Cruz de Mudela, San Esteban de los Patos.
- Church and crown beyond saints: del Obispo, del Arzobispo, del Abad, del Prior, de los Frailes, de las Monjas
  (church landlords), de Calatrava, de Santiago, de la Orden (military orders), del Rey, de la Reina, de los
  Caballeros. Marian titles (Concepción, Dolores, Rosario, Trinidad) are a Latin American habit: Spain has del Rosario
  3, Santa Fe 2, Los Santos, Milagro.
- Verb compounds: Cantagallo ("the rooster sings", Salamanca), Gallocanta (the same, Zaragoza), Cantarranas (frogs
  sing), Cantalobos, Espantapalomas ("scare the doves"), Matalebreras.

### The other languages

- Catalan: the Castilian shape with its own words. Sant/Santa 9%, Vila- (Vilanova is Villanueva), Vall-, Castell-,
  Puig- (hill), Font- (spring), Mont-, Beni- 34 in Valencia. Tails: del Vallès 14, de Mar 12, del Penedès 9, de
  Llobregat 9, del Camp 8, de Dalt and de Baix (upper and lower), d' before a vowel. Articles are lower case (l'Hospitalet,
  la Pobla).
- Galician: Vila-, Ponte- (bridge), Porto, Riba-, Castro-, Pobra (Puebla). Joiners do, da, dos, das. Articles O, A, Os,
  As (O Porriño). Endings -eiro/-eira, -iño. Two thirds one word.
- Basque: a separate system with no "de". Roots plus a place suffix: Mendi- (mountain), Berri- (new), Larra-
  (meadow), Zubi- (bridge), Ibar- (valley), Iturri- (spring), Etxe- (house), with -eta, -aga, -ola, -tza, -egi
  ("place of"), and -ain in Navarre. Txoritokieta is "bird place" (txori + toki + eta).
- Canary: Castilian shapes over native Guanche words: San Bartolomé de Tirajana, Los Llanos de Aridane, Santiago del
  Teide, La Matanza de Acentejo. The most saints of any area. Pájara ("hen bird", origin disputed) on Fuerteventura.

### Birds and bugs in real names

About 1 in 100 municipalities. They show up in five shapes:
- Place-of word, the most common: Palomar/Palomares (dovecote), Colmenar (apiary, 6 municipalities: Colmenar Viejo,
  Colmenarejo), Grajal/Grajera (rookery), Abejar, Abejuela (bees), Perdiguera (partridge), Aguilar (eagle, 12),
  Colomers and Colomera (Catalan dove), Corbera (Catalan crow, by the usual reading), Formigal (ants, Aragon), Abelleira (Galician apiary).
- Tail: Mota del Cuervo, Sotillo de las Palomas, San Esteban de los Patos, Santa Colomba de las Monjas, Villanueva del
  Grillo (a Burgos village), Baldío de la Grulla, Moscas del Páramo.
- The creature alone: El Cuervo, Hormigos (ants), Moscardón (blowfly), Gavilanes (sparrowhawks), Codorniz (quail),
  Tórtoles (turtle doves), Pájara, El Milano (kite), Vespella (Catalan wasp).
- Creature word plus qualifier: Colmenar Viejo, Tórtola de Henares, Grajal de Campos, Abella de la Conca.
- Verb: Gallocanta, Cantagallo.
Gulls name coves and capes, not towns: Bahía de las Gaviotas, Punta Gaviota, El Castro de las Gaviotas. A gull name
fits a coastal or port town. Folk names mix church and bugs: the praying mantis is "santateresa", the ladybird
"mariquita" or "vaquita de San Antón", the dragonfly "caballito del diablo", and English "ladybird" is Our Lady's bird.

## English forms

Spain's towns have no English names, only spellings (Seville, Saragossa, Majorca), so the English mode is ours.
English place names have a match for most Spanish parts, often on the other side of the head:
- de Arriba, de Abajo: Upper, Lower (Upper Slaughter). Alto, Bajo: High, Nether (Nether Wallop). Mayor: Much (Much
  Hadham). Viejo, Nuevo: Old, New. Villanueva: Newton.
- Real, del Rey, de la Reina: Royal, Kings, Queens (Kings Langley). del Obispo, del Abad, de los Frailes, de las
  Monjas: Bishops, Abbots, Friars, Nuns (Bishops Stortford, Abbots Langley). Puebla del Obispo: Bishopton.
- del Río: on the Water (Bourton-on-the-Water). del Campo: in the Fields (St Martin-in-the-Fields). de Mar: on Sea.
  de la Sierra, del Monte: on the Hill (Harrow on the Hill).
- Saint plus creature keeps "of the": St Mary in the Marsh (Kent), Saint Mary-of-the-Woods (Indiana).
- Santa Cruz is "Holy Cross" in the usual gloss. "St Cross" is real too (the Hospital of St Cross, Winchester).
- Heads: Valle Valley, Fuente Well, Torre Tower, Puente Bridge, Vega Meadow, Soto/Sotillo Grove, Peña Crag, Mota
  Mound, Puerto Port or Pass, Cuevas Caves. Place-of words: Palomar Dovecote, Colmenar Hives, Grajal Rookery,
  Hormiguero Anthill, Aguilar Eyrie.
- Real English bird and bug towns: Crowborough, Cranbrook (crane), Hawkhurst, Finchley, Swallowfield, Cricket St
  Thomas (Somerset).

## Constraints the pattern must keep

- 31 characters at most in both languages. "San Bartolomé de las Golondrinas" is 32, so long saints pair with short
  creatures.
- Each creature carries gender and number so the article agrees: del Grillo, de la Grulla, de los Patos, de las
  Gaviotas. Each head carries gender for its qualifier: Colmenar Viejo, Torre Vieja.
- Bare "de" proper tails (rivers, districts) don't translate and our rivers have no names, so the generator uses
  common-noun tails only.
- A 1024 map holds a few hundred towns. With every name carrying a creature, 60 or more creatures keep each one rare.
- The site kind our world generation gives a town (`SettlementKind` in `worldgen/towns.h`: Port, Plain, River, Coast,
  Valley, Pass, Island) can pick the head at founding by shaping the seed bits: Puerto for ports, Valle for valleys,
  Isla for islands, "del Río" for river towns, gulls and ducks only by water. The name stays a function of the seed.

## Decided (user, 2026-11-10)

- A creature in every name, but the abstract shape (Rincón de la Victoria) carries none (user, 2026-11-19). Castilian
  only for now. Catalan, Galician and Basque can come later, Basque with rules of
  its own. More word topics come later too.
- Two styles in the Town names dropdown, "Bugos (Spanish)" and "Bugos (English)", after Catalan. The language is
  picked with the world and never switches mid-game, so every player sees the same names. Both styles share one
  renderer that takes the language.
- "Bugos (Spanish)" is the default style for new games in our build, whatever the interface language.
- English mixes natural and word for word. Santa Cruz is Holy Cross. Saints always keep "of the".
- Fused heads as the user asked: Valdegaviotas, Torrepéscido.
- The town's site picks its head and its creature, so names make sense.
- The mod never says "bichos". The in-joke word is always bugo and Bugos, in Spanish and English (user).

### Words (user's list)

Spanish plurals are regular (+s, or +es after a consonant, the accent following the stress: atunes, salmones,
boquerones, líquenes, jabalíes) unless the table says. English plurals add s unless the table says. Mass words have
no plural. Where: sea (port, coast, island), fresh (river, valley), water (all five), land (everywhere). Sings marks
the creatures that take Canta-. User spellings stay as typed: gaboota and péscido are in-jokes, escalopéndrido (the
real word is escolopéndrido) and líquen (RAE: liquen) are kept until the user says otherwise. Moss and cope stay
English in Spanish. Gaviota and gaboota are both seagull, musgo and moss both moss, so an English world's uniqueness
check keeps them from naming two towns the same. Garza, burro and mosquito were added later (user, 2026-11-12).

| Spanish | Gender | English | Where | Notes |
|---|---|---|---|---|
| gaviota, gaboota | f | seagull | sea | sings |
| pelícano | m | pelican | water | |
| garza | f | heron | water | |
| cuervo, córvido | m | raven, corvid | land | sings |
| corneja, graja | f | crow, rook | land | sings |
| pico de zapato | m | shoebill | fresh | plural picos de zapato |
| atún, túnido | m | tuna (plural tuna), tunid | sea | |
| salmón, salmónido | m | salmon (plural salmon), salmonid | fresh | |
| merluza | f | hake (plural hake) | sea | |
| siluro | m | catfish (plural catfish) | fresh | |
| pez espada | m | swordfish (plural swordfish) | sea | plural peces espada |
| sardina | f | sardine | sea | |
| boquerón | m | anchovy (plural anchovies) | sea | |
| péscido | m | fishid | water | |
| vaca | f | cow | land | sings |
| toro, jabalí, jabato | m | bull, boar, boarlet | land | toro sings |
| burro | m | donkey | land | sings |
| foca | f | seal | sea | sings |
| grillo | m | cricket | land | sings |
| búho, autillo, mochuelo | m | owl, scops owl, little owl | land | sings |
| lechuza | f | barn owl | land | sings |
| hormiga, cigarra, araña | f | ant, cicada, spider | land | cigarra sings |
| mosquito | m | mosquito (plural mosquitoes) | land | |
| bugo, cobugo | m | bugo, cobugo | land | |
| bugo hoja, bugo palo | m | leaf bugo, stick bugo | land | plurals bugos hoja, bugos palo |
| escalopéndrido | m | scolopendrid | land | |
| cangrejo | m | crab | water | |
| pantera negra | f | black panther | land | plural panteras negras |
| rana | f | frog | fresh | sings, Cantarranas |
| mapache, isópodo | m | raccoon, isopod | land | |
| copépodo | m | copepod | water | |
| musgo, moss, líquen | m | moss, moss, lichen | land | musgo and moss mass |
| neoave, paleoave | f | neoave, paleoave | land | sings, la neoave |
| cope, carbón, goy | m | cope, coal, goy | land | mass |
| gema, soja | f | gem, soy | land | soja mass |

### Shapes

| Shape | Share | Spanish | English |
|---|---|---|---|
| Head + de + creature | 28% | Valle de las Gaviotas, Cuevas del Grillo | Seagull Valley, or Valley of the Seagulls |
| Fused head + creature | 14% | Valdegaviotas, Torrepéscido | Seagulldale, Fishid Tower |
| Saint + de + creature | 10% | Santa Cruz del Grillo | Holy Cross of the Cricket |
| Place-of word | 9% | Grajal, Carboneras, El Grajal Bermejo | Rookery, Coalpits, The Red Rookery |
| Creature alone | 9% | Los Cuervos, Gaboota, Cuervo Negro | The Ravens, Seagull, Black Raven |
| Canta + creature | 7% | Cantagrillos | Cricketsong |
| Bena + creature | 5% | Benagrillo, Benatún | Cricketham, Tunaham |
| Casa + creature | 4% | Casagrillo | Crickethouse |
| Sibling | 4% | Grajal el Grande, Valdegrillo el Chico, Grajalejo | Great Rookery, Little Cricketdale, Lesser Rookery |
| Head + de la + abstract | 4% | Rincón de la Victoria, Torre del Rosario | Victory Nook, Rosary Tower |
| Hyphen | 3% | Gaviota-Cala, Grajal-Puerto | Seagull-Cove, Rookery-Pass |
| Seaside | 3% | Gaviota Costa, Grillo Pueblo | Seagull Coast, Cricket Village |

- Joiners agree with the creature: del, de la, de los, de las. Spanish capitalizes the nouns and keeps de and the
  articles lower case (Valle de los Picos de Zapato). English title-cases every word. A seed bit picks singular or
  plural, and on the first shape natural ("Seagull Valley", the creature singular) or word for word ("Valley of the
  Seagulls").
- Fused words lower-case the creature and keep its accent (Valdebúhos). They drop the head's last letter where the
  creature starts with it (Casarañas, Benatún) and double an r after the head's vowel (Cantarranas, as in Villarreal).
  A multi-word creature never fuses, so a fused, Bena- or Casa- name with one becomes a head + de + creature name, and
  never takes Canta-. A creature that doesn't sing falls back to a fused head. English fused forms glue a one-word creature
  (Seagulldale, Cowton, Ravenwell, Owlchester, Cricketsong) and space a longer one (Barn Owl Dale).
- Fused heads: Valde- -dale (valley, pass, plain, river), Torre- Tower (all sites), Villa- -ton (land, plain, river),
  Fuente- -well (land, valley, pass), Castro- -chester (pass, land), Monte- Mount (pass, valley). Bena- and Casa- have
  shapes of their own at every site. Bena- ("sons of", Benalmádena) is English -ham (Frogham), since -ing, "people of",
  reads as a verb after a creature (Frogging). Casa- is -house (Woodhouse). Both space a longer creature (Barn Owl Ham).
- Place-of words, each with its creature's Where: Grajal Rookery, Corvera Raven Roost, Hormiguero Anthill,
  Carboneras Coalpits, Cigarral Cicada Grove, Cangrejal Crab Marsh, Toral Bullfield, Vaquerizas Cowsheds, Sardinero
  Sardine Wharf, Buguera Bugo Farm, Pesquera Fishery, Almadraba Tuna Trap. A seed bit adds the article (El Grajal, The
  Rookery). Diminutives for the sibling shape, -ejo after a consonant and -illo after a vowel (Colmenarejo): Grajalejo,
  Corverilla, Hormiguerillo, Carbonerillas, Cigarralejo, Cangrejalejo, Toralejo, Vaquericillas, Sardinerillo,
  Buguerilla, Pesquerilla, Almadrabilla.
- Saints: Santa María St Mary, Santa Cruz Holy Cross, San Martín St Martin, San Pedro St Peter, San Miguel St
  Michael, San Juan St John, San Esteban St Stephen, San Vicente St Vincent, San Cristóbal St Christopher, San
  Bartolomé St Bartholomew, Santo Domingo St Dominic, Santa Marta St Martha, Santiago St James, San Antón St Anthony,
  Santa Olalla St Eulalia, San Roque St Roch, Santa Bárbara St Barbara, San Telmo St Elmo.
- A third of fused, place-of and Canta- names take a qualifier. English puts most of them first: de Arriba Upper, de
  Abajo Lower, Real Kings, Mayor Much, del Obispo Bishops, de los Frailes Friars. Site tails go last: del Río on the
  Water (river), de Mar on Sea (port, coast, island), de la Sierra on the Hill (pass, valley), del Campo in the Fields
  (plain, land). Qualifiers and site tails go on the one-word shapes: fused, place-of, Canta-, Bena- and Casa-.
- Colours go on a quarter of place-of words and of bare creatures alone with a one-word Spanish name. Spanish puts the
  colour after the word and makes it agree, English puts it first: Negro Black, Blanco White, Bermejo Red (Cuervo Negro, Las Vacas Blancas, El Grajal Bermejo).
- Sibling: a one-word shape (fused, place-of, creature alone, Canta-, Bena-, Casa-) bare, singular and with no article,
  then el Grande Great or el Chico Little, or a third of the time the place-of word's diminutive, Lesser in English
  (Alhaurín el Grande, Alfarnatejo). el Grande and el Chico stay masculine after any word, as the town is "el pueblo".
  English Little Owl (Mochuelo) takes Lesser for Little, never Little Little Owl. No pairing logic: each town draws its own, so a pair shows only by chance.
- Seaside: the same bare one-word base with Costa Coast at a port, coast or island and Pueblo Village elsewhere (Mijas
  Costa, Mijas Pueblo). English avoids Beach, the Playa head's word, so Seagull Coast and Seagull Beach stay apart.
- Abstract: a head, half the time Rincón Nook or Cortes Courts, otherwise the site's head, then de la or del and an
  abstract noun. English puts the noun first (Victory Nook). Nouns: Victoria Victory, Frontera Border, Concepción
  Conception, Esperanza Hope, Paz Peace, Soledad Solitude, Merced Mercy, Gloria Glory, Rosario Rosary (m), Consuelo
  Solace (m), Triunfo Triumph (m).
- Hyphen: a singular first word, a hyphen and a head (Vélez-Málaga). The first word is the creature half the time and
  its place-of word otherwise. The head is drawn as for head + de + creature. English keeps the order (Seagull-Cove). Neither word may hold a space in either language,
  so a two-word creature takes the place-of word, and with both two-word the name falls back to head + de + creature.

### Heads by site

The site's own heads two times in three, land heads otherwise. Land towns, and towns founded with no site, take land
heads only.

| Site | Heads |
|---|---|
| Port | Puerto Harbour, Bahía Bay |
| Coast | Playa Beach, Cala Cove, Punta Point, Cabo Cape |
| Island | Isla Isle, Peñón Rock |
| River | Puente Bridge, Vado Ford, Ribera Bank, Vega Meadow |
| Valley | Valle Valley, Hoya Hollow, Hoz Gorge |
| Pass | Puerto Pass, Peña Crag, Alto Heights |
| Plain | Campo Field, Llano Flats, Páramo Moor, Vega Meadow |
| Land | Villa Town, Villanueva Newton, Torre Tower, Fuente Spring, Casas Cottages, Castillo Castle, Mota Mound, Soto Grove, Aldea Hamlet, Cuevas Caves, Canillas Runnels |

Creatures follow Where: a water site draws from its water creatures half the time, land creatures otherwise. A land
site never names a sea or river creature.

Cuevas and Canillas are plural, but the joiner agrees with the creature (Cuevas del Becerro), so heads carry no gender.

### Seed and checks

- Seed bits: 29-31 the site, 28 the sibling bit, 27 Costa (with the sibling bit). The other 27 bits and the site seed a
  splitmix64 stream. Every word and shape is a draw from it, so shapes take no bits of their own and new ones cost
  none. The stream skips bits 27-28. Distinct names stay bound by 2^27 per site, far past a map's few hundred towns.
- Draw order: shape, creature, plural, English natural form, article, head, fused head, place-of word, saint,
  qualifier (a third: site tail a third of those), colour (a quarter), abstract noun, abstract head, hyphen lead,
  sibling tail, sibling base. Reordering or adding a draw before the end renames every town.
- The site is written at founding and the rest of the seed is random, so the name stays a function of the seed. Planned
  towns pass their `SettlementKind`, hamlets read coast or mountain from `PeepTileTags` (mountain is valley), and every
  other founding (random towns, the Found town window) is land. Founding clears the sibling bits.
- A hamlet (`FoundHamlet` in `peeps/peep_town.cpp`) half the time takes its founder's seed with the sibling bit, and
  Costa when it stands by the sea, so it reads as the founder's words with Pueblo or Costa (Gaviota and Gaviota Costa).
  It shares only a one-word founder name of this world's style that the player never renamed, and keeps the founder's
  site bits. Its tail replaces the founder's tail and colour, and it drops the article but keeps a diminutive and the
  plural (Corverilla Pueblo, Cuervos Pueblo). When the name is taken or too long, it draws its own.
- Each style checks length (below 32) and uniqueness in its own language only, as every built-in style does, since
  the language never changes after the world is made.
