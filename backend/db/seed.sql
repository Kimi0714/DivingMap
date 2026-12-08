-- @file seed.sql
-- @brief Seed data: real dive sites with an introduction each, owned by a guide account that cannot log in.
--
-- Real dive sites: name, location and introduction; names and introductions are in English. The coordinates
-- and the facts in the introductions are taken from the corresponding English Wikipedia articles (the
-- article URL is at the end of each row). The coordinates are the position the article gives; for large
-- areas (archipelagos, national parks) the centre point is marked.
--
-- Each dive site comes with one introduction (About this site), owned by a reference account named
-- Dive Site Guide that cannot log in, so that the site cards, the hover preview and "Discover" all show a
-- description. They are encyclopedia-style descriptions, not anybody's trip report.
--
-- Safe to run repeatedly: dive sites with the same name and introductions that already exist are not
-- inserted again.
--
--   docker compose exec -T db psql -U divingmap -d divingmap < backend/db/seed.sql

begin;

create temporary table seed_sites (
    name    text,
    lon     float8,
    lat     float8,
    country text,
    intro   text,
    source  text
) on commit drop;

insert into seed_sites (name, lon, lat, country, intro, source) values
    ('Poor Knights Islands', 174.75, -35.5, 'NZ',
     'A group of volcanic islands about 22 km off the east coast of Northland, New Zealand, surrounded by a no-take marine reserve. Known for arches, caves and kelp forests, with subtropical fish brought in by a warm current.',
     'https://en.wikipedia.org/wiki/Poor_Knights_Islands'),
    ('Goat Island Marine Reserve', 174.7979, -36.2652, 'NZ',
     'Officially the Cape Rodney–Okakari Point Marine Reserve. Established in 1975 as New Zealand''s first marine reserve; all fishing is prohibited. Schools of snapper can be seen straight from the beach, which makes it popular with beginners and snorkellers.',
     'https://en.wikipedia.org/wiki/Cape_Rodney-Okakari_Point_Marine_Reserve'),
    ('Rainbow Warrior Wreck', 173.9349, -34.9748, 'NZ',
     'The Greenpeace ship bombed by French agents in Auckland harbour in 1985. In 1987 the hull was towed north and scuttled near the Cavalli Islands as an artificial reef, now covered in anemones.',
     'https://en.wikipedia.org/wiki/Rainbow_Warrior_(1955)'),
    ('HMNZS Canterbury Wreck', 174.2944, -35.1938, 'NZ',
     'A Leander-class frigate of the Royal New Zealand Navy, in service from 1971 to 2005. She was scuttled in the Bay of Islands in 2007 as an artificial reef and sits upright.',
     'https://en.wikipedia.org/wiki/HMNZS_Canterbury_(F421)'),
    ('MS Mikhail Lermontov Wreck', 174.2195, -41.0421, 'NZ',
     'A Soviet ocean liner that struck rocks near Port Gore in the Marlborough Sounds and sank in February 1986. One of the few large cruise-ship wrecks accessible to recreational divers.',
     'https://en.wikipedia.org/wiki/MS_Mikhail_Lermontov'),
    ('Mokohinau Islands', 175.1167, -35.9167, 'NZ',
     'A small island group about 100 km northeast of Auckland. Far from the mainland, so little affected by coastal run-off.',
     'https://en.wikipedia.org/wiki/Mokohinau_Islands'),
    ('Hen and Chicken Islands', 174.7333, -35.9333, 'NZ',
     'An island group east of the Northland Peninsula, about 40 km southeast of Whangārei. The islands themselves are a nature reserve.',
     'https://en.wikipedia.org/wiki/Hen_and_Chicken_Islands'),
    ('Aldermen Islands', 176.0833, -36.9667, 'NZ',
     'A cluster of rocky islets off the Coromandel Peninsula, about 20 km east of the mouth of the Tairua River. Named by Captain Cook in 1769.',
     'https://en.wikipedia.org/wiki/Aldermen_Islands'),
    ('Whakaari / White Island', 177.1825, -37.52, 'NZ',
     'An active volcano about 48 km off the Bay of Plenty coast. Access has been restricted since the 2019 eruption; check current local rules before planning a trip.',
     'https://en.wikipedia.org/wiki/Whakaari_/_White_Island'),
    ('Milford Sound', 167.9056, -44.6481, 'NZ',
     'A fiord in Fiordland National Park in the southwest of the South Island, with a marine reserve. A dark layer of fresh rainwater on the surface blocks sunlight, so black coral that normally lives deep grows at shallow depths here.',
     'https://en.wikipedia.org/wiki/Milford_Sound'),
    ('SS Yongala Wreck', 147.6253, -19.3044, 'AU',
     'A passenger steamship built in 1903 that sank in a cyclone off Queensland in March 1911 with the loss of all 122 people aboard. The wreck was only found in 1958 and is now a protected site known for its dense marine life.',
     'https://en.wikipedia.org/wiki/SS_Yongala'),
    ('Cod Hole', 145.6636, -14.6642, 'AU',
     'A dive site on the northern Great Barrier Reef, famous for its resident large potato cod that are unafraid of divers.',
     'https://en.wikipedia.org/wiki/Cod_Hole'),
    ('Ningaloo Reef', 113.8103, -22.5625, 'AU',
     'A World Heritage site in Western Australia, about 1,200 km north of Perth. The fringing reef runs for about 260 km close to shore and is known for its annual whale shark season.',
     'https://en.wikipedia.org/wiki/Ningaloo_Coast'),
    ('Sipadan', 118.6288, 4.1147, 'MY',
     'Malaysia''s only oceanic island, formed by coral growing on an extinct volcanic cone that rises about 600 m from the seabed. Known for turtles and large schools of barracuda and jacks. Diving requires a permit and daily numbers are limited.',
     'https://en.wikipedia.org/wiki/Sipadan'),
    ('Richelieu Rock', 98.0219, 9.3633, 'TH',
     'An isolated limestone pinnacle in the Andaman Sea about 45 km from the mainland, part of Mu Ko Surin National Park. Known for dense soft corals and occasional whale sharks.',
     'https://en.wikipedia.org/wiki/Richelieu_Rock'),
    ('Similan Islands', 97.6408, 8.6525, 'TH',
     'An archipelago and national park in the Andaman Sea off Phang Nga Province, Thailand. Open to visitors only during the dry season and mostly dived from liveaboards.',
     'https://en.wikipedia.org/wiki/Similan_Islands'),
    ('USAT Liberty Wreck, Tulamben', 115.5925, -8.2775, 'ID',
     'A US Army transport ship torpedoed by a Japanese submarine in January 1942 and beached on the northeast coast of Bali. The 1963 eruption of Mount Agung pushed the hull into the sea. The wreck lies close to the beach at Tulamben and is an easy shore dive.',
     'https://en.wikipedia.org/wiki/USAT_Liberty'),
    ('Nusa Penida', 115.5333, -8.7333, 'ID',
     'An island southeast of Bali, across the Badung Strait. Known for manta rays and seasonal sightings of ocean sunfish; some sites have strong currents.',
     'https://en.wikipedia.org/wiki/Nusa_Penida'),
    ('Raja Ampat', 130.5079, -0.2333, 'ID',
     'The Four Kings archipelago off the northwest tip of the Bird''s Head Peninsula of New Guinea: four main islands and more than 1,500 small ones. It lies in the Coral Triangle and has exceptionally rich marine life.',
     'https://en.wikipedia.org/wiki/Raja_Ampat_Islands'),
    ('Komodo National Park', 119.4894, -8.5433, 'ID',
     'A national park in the Lesser Sunda Islands covering Komodo, Padar, Rinca and more than twenty smaller islands. Komodo dragons on land; strong currents, manta rays and big schools of fish underwater.',
     'https://en.wikipedia.org/wiki/Komodo_National_Park'),
    ('Lembeh Strait', 125.2218, 1.4497, 'ID',
     'The strait between Sulawesi and Lembeh Island, with the town of Bitung on its western shore. Famous for sea slugs and other small creatures, and a well-known muck diving destination.',
     'https://en.wikipedia.org/wiki/Lembeh_Strait'),
    ('Bunaken National Park', 124.65, 1.6667, 'ID',
     'A marine park at the northern tip of Sulawesi, near the centre of the Coral Triangle, with around 390 recorded coral species. Known for its steep coral walls.',
     'https://en.wikipedia.org/wiki/Bunaken_National_Park'),
    ('Tubbataha Reefs', 119.8675, 8.9533, 'PH',
     'A natural park and World Heritage site in the middle of the Sulu Sea, made up of two large atolls and the smaller Jessie Beazley Reef. Remote, and reachable only by liveaboard.',
     'https://en.wikipedia.org/wiki/Tubbataha_Reef'),
    ('Malapascua', 124.1161, 11.3347, 'PH',
     'A small island off the northern tip of Cebu, only about 2.5 km by 1 km. Known as a reliable place to see thresher sharks.',
     'https://en.wikipedia.org/wiki/Malapascua'),
    ('Apo Island', 123.2667, 9.0667, 'PH',
     'A small volcanic island about 7 km off the southeastern tip of Negros. The surrounding waters are managed and protected by the local community, and turtles are common.',
     'https://en.wikipedia.org/wiki/Apo_Island'),
    ('Green Island', 121.483, 22.6667, 'TW',
     'A volcanic island about 33 km off the east coast of Taiwan. The Kuroshio Current keeps the water clear.',
     'https://en.wikipedia.org/wiki/Green_Island,_Taiwan'),
    ('Yonaguni Monument', 123.0114, 24.4358, 'JP',
     'A submerged rock formation off Yonaguni, the southernmost of Japan''s Ryukyu Islands, with terraces and step-like shapes. Whether it is natural or man-made is still debated.',
     'https://en.wikipedia.org/wiki/Yonaguni_Monument'),
    ('Blue Corner', 134.2203, 7.1336, 'PW',
     'A section of Palau''s barrier reef shaped like a submerged peninsula jutting into the Pacific, with steep walls on both sides and a large cavern called Blue Holes to the north. Strong currents bring sharks and schooling fish.',
     'https://en.wikipedia.org/wiki/Blue_Corner'),
    ('Jellyfish Lake', 134.3761, 7.1611, 'PW',
     'A marine lake on Eil Malk in Palau''s Rock Islands, home to huge numbers of jellyfish. Snorkelling only; scuba diving is not allowed.',
     'https://en.wikipedia.org/wiki/Jellyfish_Lake'),
    ('Chuuk Lagoon', 151.735, 7.415, 'FM',
     'A large atoll lagoon in the Federated States of Micronesia, formerly known as Truk. It was a major Japanese naval base in World War II, and the many ships sunk by a US air attack in 1944 make it one of the world''s best-known wreck diving destinations.',
     'https://en.wikipedia.org/wiki/Chuuk_Lagoon'),
    ('Blue Hole, Dahab', 34.5374, 28.5722, 'EG',
     'On the Gulf of Aqaba coast of southeast Sinai, a few kilometres north of Dahab. The hole is just over 100 m deep, with a shallow opening to the sea at about 6 m known as the saddle. A deeper passage to open water lies beyond recreational limits and has claimed many lives; dive within your certification.',
     'https://en.wikipedia.org/wiki/Blue_Hole_(Red_Sea)'),
    ('SS Thistlegorm Wreck', 33.92, 27.8142, 'EG',
     'A British cargo steamship built in 1940 and sunk by German bombers in the Red Sea in 1941, near Ras Muhammad National Park. Her wartime cargo can still be seen in the holds.',
     'https://en.wikipedia.org/wiki/SS_Thistlegorm'),
    ('Ras Muhammad National Park', 34.2097, 27.7694, 'EG',
     'A national park at the southern tip of the Sinai Peninsula, with the Gulf of Suez to the west and the Gulf of Aqaba to the east.',
     'https://en.wikipedia.org/wiki/Ras_Muhammad_National_Park'),
    ('Elphinstone Reef', 34.8603, 25.3086, 'EG',
     'A standalone reef in the Egyptian Red Sea about 30 km north of Marsa Alam. Its coral community is dominated by soft corals.',
     'https://en.wikipedia.org/wiki/Elphinstone_Reef'),
    ('Great Blue Hole', -87.5344, 17.3153, 'BZ',
     'A giant marine sinkhole near the centre of Lighthouse Reef, about 70 km off the coast of Belize. It is circular, 318 m across and 124 m deep.',
     'https://en.wikipedia.org/wiki/Great_Blue_Hole'),
    ('Cenote Dos Ojos', -87.3919, 20.3247, 'MX',
     'Part of a flooded cave system north of Tulum on Mexico''s Yucatán Peninsula. Exploration began in 1987 and is still going on. The water is fresh and very clear.',
     'https://en.wikipedia.org/wiki/Dos_Ojos'),
    ('Palancar Reef', -87.0261, 20.3439, 'MX',
     'A large coral reef on the southwest side of Cozumel, within the Arrecifes de Cozumel National Park. It is divided into sections by depth and coral formation; dives range from about 15 to 34 m, with many coral swim-throughs.',
     'https://en.wikipedia.org/wiki/Palancar_Reef'),
    ('Bonaire National Marine Park', -68.2937, 12.1717, 'BQ',
     'Established in 1979 and one of the oldest marine reserves in the world. It covers the sea around Bonaire and Klein Bonaire from the high-water line down to 60 m.',
     'https://en.wikipedia.org/wiki/Bonaire_National_Marine_Park'),
    ('Dean''s Blue Hole', -75.0086, 23.1064, 'BS',
     'In a bay west of Clarence Town on Long Island, Bahamas. At 202 m it is one of the deepest blue holes in the world and a famous freediving venue.',
     'https://en.wikipedia.org/wiki/Dean''s_Blue_Hole'),
    ('Darwin Island', -92.003, 1.678, 'EC',
     'An isolated island at the northern end of the Galápagos, the tip of an extinct volcano. Landing is not permitted; it is dived from liveaboards.',
     'https://en.wikipedia.org/wiki/Darwin_Island'),
    ('Cocos Island', -87.0611, 5.5281, 'CR',
     'A volcanic island in the Pacific belonging to Costa Rica, about 550 km from the mainland. Reachable only by liveaboard and known for its schools of sharks.',
     'https://en.wikipedia.org/wiki/Cocos_Island'),
    ('Molokini', -156.4961, 20.6333, 'US',
     'A crescent-shaped, partly submerged volcanic crater between Maui and Kahoʻolawe in Hawaii. The part above water forms a small uninhabited islet.',
     'https://en.wikipedia.org/wiki/Molokini'),
    ('Silfra', -21.118, 64.2543, 'IS',
     'A rift in Þingvallavatn lake in Iceland''s Þingvellir National Park, on the divergent boundary between the North American and Eurasian plates.',
     'https://en.wikipedia.org/wiki/Silfra'),
    ('MS Zenobia Wreck', 33.6508, 34.8894, 'CY',
     'A Swedish-built roll-on/roll-off ferry launched in 1979 that capsized and sank near Larnaca, Cyprus, in June 1980. She lies on her port side in about 42 m of water.',
     'https://en.wikipedia.org/wiki/MS_Zenobia'),
    ('Aliwal Shoal', 30.8872, -30.2669, 'ZA',
     'A rocky reef about 5 km off the coast of KwaZulu-Natal, South Africa, formed from an ancient sand dune. It supports hard and soft corals and a mix of tropical and subtropical fish.',
     'https://en.wikipedia.org/wiki/Aliwal_Shoal'),
    ('Fakarava', -145.6333, -16.3, 'PF',
     'An atoll in the west of the Tuamotu group in French Polynesia. About 60 km long, it is the second largest atoll in the group.',
     'https://en.wikipedia.org/wiki/Fakarava'),
    ('Tiputa Pass, Rangiroa', -147.629, -14.973, 'PF',
     'A channel connecting the lagoon of Rangiroa to the open ocean. Rangiroa is the largest atoll in the Tuamotus.',
     'https://en.wikipedia.org/wiki/Tiputa_Pass'),
    ('SS President Coolidge Wreck', 167.2352, -15.5242, 'VU',
     'An American ocean liner completed in 1931 and converted to a troopship in World War II. She was sunk by mines at Espiritu Santo in October 1942.',
     'https://en.wikipedia.org/wiki/SS_President_Coolidge'),
    ('Beqa Lagoon', 178.1333, -18.4, 'FJ',
     'Beqa is an island about 10 km south of Fiji''s main island, Viti Levu. The surrounding lagoon is a well-known local diving area.',
     'https://en.wikipedia.org/wiki/Beqa'),
    ('Rainbow Reef', 179.9322, -16.777, 'FJ',
     'A reef in the Somosomo Strait between the Fijian islands of Taveuni and Vanua Levu, known for its brightly coloured soft corals.',
     'https://en.wikipedia.org/wiki/Rainbow_Reef'),
    ('Vavaʻu', -173.9836, -18.6514, 'TO',
     'An island group in Tonga made up of one large island and about 40 smaller ones. The main town is Neiafu.',
     'https://en.wikipedia.org/wiki/Vava%CA%BBu');

insert into dive_sites (name, location, country)
select v.name, ST_SetSRID(ST_MakePoint(v.lon, v.lat), 4326)::geography, v.country
  from seed_sites v
 where not exists (select 1 from dive_sites s where s.name = v.name);

-- The password hash is deliberately written in an invalid format, so this account cannot log in.
insert into users (email, password_hash, nickname)
values ('guide@divingmap.invalid', '!', 'Dive Site Guide')
on conflict (email) do nothing;

insert into posts (site_id, user_id, title, content, visibility)
select s.id, u.id, 'About this site', v.intro || E'\n\nSource: Wikipedia, ' || v.source, 'public'
  from seed_sites v
  join dive_sites s on s.name = v.name
  join users u on u.email = 'guide@divingmap.invalid'
 where not exists (select 1 from posts p where p.site_id = s.id and p.user_id = u.id);

commit;
