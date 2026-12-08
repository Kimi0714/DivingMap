#!/usr/bin/env python3
# @file seed_photos.py
# @brief Attaches a freely licensed Wikimedia Commons photo to each dive-site introduction from seed.sql.
"""Add photos to the dive-site introductions created by seed.sql.

The photos come from Wikimedia Commons and are all freely licensed (public domain, CC0, CC BY or
CC BY-SA). The script downloads the 1280-pixel-wide version of each photo, uploads it to the local object
storage, attaches it to the introduction of the matching dive site, and appends the author and the licence
to the end of the introduction -- the CC licences require attribution.

Import seed.sql first, then run from the repository root:

    python3 backend/scripts/seed_photos.py

Safe to run repeatedly: the object key is computed from the file name, and photos that are already attached
are skipped. Only the standard library is used; curl and docker compose are needed in addition.
The address and credentials of the object storage are read from the environment variables
S3_ENDPOINT / S3_REGION / S3_BUCKET / S3_ACCESS_KEY / S3_SECRET_KEY; the defaults match docker-compose.yml.
"""

import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import time
import urllib.parse

GUIDE_EMAIL = "guide@divingmap.invalid"
WIDTH = 1280
# Wikimedia requires automated clients to identify themselves; only a generic name is given here.
USER_AGENT = "divingmap-seed/0.1 (local development script)"

# (dive site name, file name on Commons, author, licence)
PHOTOS = [
    ("Poor Knights Islands", "Archway_Island_south_of_Aorangi_Island_2.jpg", "Pseudopanax at English Wikipedia", "Public domain"),
    ("Goat Island Marine Reserve", "Goat_Island_-_panoramio.jpg", "Korkut Tas", "CC BY-SA 3.0"),
    ("Rainbow Warrior Wreck", "Schip_Rainbow_Warrior_van_Greenpeace_in_Scheveningen,_Bestanddeelnr_930-2632.jpg", "Koen Suyk / Anefo", "CC0"),
    ("HMNZS Canterbury Wreck", "HMNZS_Canterbury_(F421)_underway_at_sea,_circa_in_1996.jpg", "U.S. Navy", "Public domain"),
    ("MS Mikhail Lermontov Wreck", "Mikhail_Lermontov_at_Tilbury_-_geograph.org.uk_-_1548525.jpg", "John Rostron", "CC BY-SA 2.0"),
    ("Mokohinau Islands", "Mokohinau_Islands_Lighthouse,_1995_(cropped).jpg", "Pat Greenfield", "CC BY 4.0"),
    ("Aldermen Islands", "Aldermen_Islands_1.jpg", "Bryndlefly", "CC BY-SA 3.0"),
    ("Whakaari / White Island", "White_Island_2013.jpg", "gérard from Nouméa", "CC BY-SA 2.0"),
    ("Milford Sound", "Milford_Sound_(New_Zealand).JPG", "Maros Mraz", "CC BY-SA 3.0"),
    ("SS Yongala Wreck", "Yongala_(ship,_1903)_-_SLV_H91.108-2943.jpg", "Allan C. Green", "Public domain"),
    ("Ningaloo Reef", "Ningaloo.jpg", "Eugene Regis", "CC BY 2.0"),
    ("Sipadan", "Pulau_Sipadan.jpg", "Bernard DUPONT", "CC BY-SA 2.0"),
    ("USAT Liberty Wreck, Tulamben", "USAT_Liberty.jpg", "U.S. Naval Historical Center", "Public domain"),
    ("Nusa Penida", "Broken_Bay,_Nusa_Penida.jpg", "Georgi Kovachev", "CC BY-SA 4.0"),
    ("Komodo National Park", "Komodo_dragon_at_Komodo_National_Park.jpg", "Adhi Rachdian", "CC BY 2.0"),
    ("Lembeh Strait", "Lembeh_Island_view_from_Port_of_Bitung.JPG", "Sakurai Midori", "CC BY 2.5"),
    ("Bunaken National Park", "Bunaken01.JPG", "Btv70", "CC BY-SA 3.0"),
    ("Tubbataha Reefs", "Tubbataha_Shark.jpg", "Simon Hefti", "CC BY-SA 3.0"),
    ("Malapascua", "Malapascua_(island),_Tropical_lagoon,_Pure_tropical_bliss,_Philippines.jpg", "Vyacheslav Argenberg", "CC BY 4.0"),
    ("Apo Island", "Apo_Island_east.jpg", "Mike Gonzalez (TheCoffee)", "CC BY-SA 3.0"),
    ("Green Island", "Green_Island_Sentinel-2B_MSI_2020-06-04.jpg", "ESA Copernicus Sentinel-2, processed by Tioura", "Attribution"),
    ("Yonaguni Monument", "Yonaguni_Monument_Terraces_midpart_NWW.jpg", "Melkov", "CC0"),
    ("Blue Corner", "Blue-Corner-2016-aerial-view-Luka-Peternel.jpg", "Luka Peternel", "CC BY-SA 4.0"),
    ("Jellyfish Lake", "Jellyfish_Lake_aerial_(March_2008).jpg", "Lukas from Munich", "CC BY 2.0"),
    ("Blue Hole, Dahab", "Blue_Whole,_Dahab.jpg", "Petar Milošević", "CC BY-SA 4.0"),
    ("SS Thistlegorm Wreck", "Thistlegorm_train_parts_minus_red_edit.jpg", "Woodym555, edited by Fir0002", "CC BY-SA 3.0"),
    ("Elphinstone Reef", "Elphinstone_Reef.jpg", "Alexander Vasenin", "CC BY-SA 4.0"),
    ("Great Blue Hole", "Great_Blue_Hole.jpg", "U.S. Geological Survey", "Public domain"),
    ("Cenote Dos Ojos", "Entrance_to_Dos_Ojos.JPG", "Dag Lindgren", "CC BY-SA 3.0"),
    ("Palancar Reef", "Palancar_reef.jpg", "Johnnie Flashlite", "CC BY-SA 4.0"),
    ("Bonaire National Marine Park", "Kleine_Bonaire-Underwater_life(js).jpg", "Michal, Wojtek & Jerzy Strzelecki", "CC BY 3.0"),
    ("Dean's Blue Hole", "Dean’s_Blue_Hole.jpg", "Oceanwave77", "CC BY-SA 4.0"),
    ("Darwin Island", "Darwinarch.jpg", "obv", "CC BY-SA 3.0"),
    ("Cocos Island", "Isla_del_coco.jpg", "J Rawls", "CC BY 2.0"),
    ("Molokini", "Molokini_Aerial.jpg", "Forest & Kim Starr", "CC BY 3.0"),
    ("Silfra", "Cañón_Silfra,_Parque_Nacional_de_Þingvellir,_Suðurland,_Islandia,_2014-08-16,_DD_056.JPG", "Diego Delso", "CC BY-SA 4.0"),
    ("Aliwal Shoal", "Arch_at_Cathedral_DSC05788a.jpg", "Peter Southwood", "CC BY-SA 3.0"),
    ("Fakarava", "Fakarava.JPG", "NASA", "Public domain"),
    ("SS President Coolidge Wreck", "S.S._President_Coolidge_at_sea,_1930s.jpg", "Los Angeles Times", "CC BY 4.0"),
    ("Beqa Lagoon", "Beqa-island.jpg", "2Cola", "CC BY-SA 4.0"),
]

S3 = {
    "endpoint": os.environ.get("S3_ENDPOINT", "http://localhost:9000").rstrip("/"),
    "region": os.environ.get("S3_REGION", "us-east-1"),
    "bucket": os.environ.get("S3_BUCKET", "divingmap"),
    "access_key": os.environ.get("S3_ACCESS_KEY", "divingmap"),
    "secret_key": os.environ.get("S3_SECRET_KEY", "divingmap-secret"),
}


def psql(sql, **variables):
    """Run SQL through psql inside the db container and return the output lines.

    Values are passed in as psql variables (written as :'name' in the SQL) and are never concatenated into
    the statement.

    @param sql SQL text to execute; fed to psql on standard input.
    @param variables psql variables as keyword arguments, name=value.
    @return The lines of psql's output (unaligned, tuples only); an empty list if there is no output.
            Raises subprocess.CalledProcessError if psql fails.
    """
    command = ["docker", "compose", "exec", "-T", "db", "psql", "-U", "divingmap", "-d", "divingmap",
               "-v", "ON_ERROR_STOP=1", "-qAt"]
    for name, value in variables.items():
        command += ["-v", f"{name}={value}"]
    # -c does not perform variable substitution, so the SQL is fed in on standard input.
    result = subprocess.run(command, input=sql, capture_output=True, text=True, check=True)
    return result.stdout.strip().splitlines()


def jpeg_size(path):
    """Read the width and height from the SOF segment of a JPEG file.

    This also confirms that what was downloaded really is a JPEG and not an error page.

    @param path Path of the file to inspect.
    @return A tuple (width, height) in pixels. Raises ValueError if the file is not a JPEG or its segment
            structure is incomplete.
    """
    with open(path, "rb") as file:
        if file.read(2) != b"\xff\xd8":
            raise ValueError("not a JPEG file")
        while True:
            marker = file.read(2)
            if len(marker) < 2 or marker[0] != 0xFF:
                raise ValueError("truncated JPEG structure")
            (length,) = struct.unpack(">H", file.read(2))
            # All of SOF0-SOF15 except C4/C8/CC carry the image dimensions.
            if 0xC0 <= marker[1] <= 0xCF and marker[1] not in (0xC4, 0xC8, 0xCC):
                _, height, width = struct.unpack(">BHH", file.read(5))
                return width, height
            file.seek(length - 2, os.SEEK_CUR)


def download(commons_file, target):
    """Download the WIDTH-pixel-wide version of a Wikimedia Commons file with curl.

    @param commons_file File name on Commons (not URL-encoded).
    @param target Local path to write the image to.
    @return None. Raises subprocess.CalledProcessError if curl fails.
    """
    # Special:FilePath redirects to the image already scaled to the requested width.
    url = ("https://commons.wikimedia.org/wiki/Special:FilePath/"
           + urllib.parse.quote(commons_file) + f"?width={WIDTH}")
    subprocess.run(["curl", "--silent", "--show-error", "--fail", "--location", "--max-time", "120",
                    "--user-agent", USER_AGENT, "--output", target, url], check=True)


def upload(path, key):
    """Upload a local JPEG to the object storage bucket configured in S3.

    @param path Local path of the file to upload.
    @param key Object key to store it under.
    @return None. Raises subprocess.CalledProcessError if curl fails.
    """
    # curl has AWS SigV4 signing built in.
    subprocess.run(["curl", "--silent", "--show-error", "--fail", "--max-time", "120",
                    "--aws-sigv4", f"aws:amz:{S3['region']}:s3",
                    "--user", f"{S3['access_key']}:{S3['secret_key']}",
                    "--header", "Content-Type: image/jpeg",
                    "--upload-file", path, f"{S3['endpoint']}/{S3['bucket']}/{key}"],
                   check=True, stdout=subprocess.DEVNULL)


def main():
    """Attach every photo in PHOTOS that is not attached yet to its dive site's introduction.

    Exits with an error message if the guide account does not exist, and with status 1 if any photo could
    not be added.
    """
    guide = psql("select id from users where email = :'email'", email=GUIDE_EMAIL)
    if not guide:
        sys.exit("guide account not found; import backend/db/seed.sql first")
    guide_id = guide[0]

    # The introductions and the existing photos are each fetched with a single query. When everything has
    # been imported already, a later run consists of just these few queries and finishes quickly.
    posts = dict(line.rsplit("|", 1) for line in psql(
        """select s.name, p.id from posts p join dive_sites s on s.id = p.site_id
            where p.user_id = :'guide'""", guide=guide_id))
    existing_keys = set(psql(
        """select ph.object_key from photos ph join posts p on p.id = ph.post_id
            where p.user_id = :'guide'""", guide=guide_id))

    added = skipped = failed = 0
    with tempfile.TemporaryDirectory() as workdir:
        for site, commons_file, author, license_name in PHOTOS:
            # The key has the same format as the ones generated by the backend's new_photo_key:
            # photos/<user id>/<32 hex digits>.jpg. The MD5 of the file name serves as the random part, so
            # repeated runs produce the same key.
            key = f"photos/{guide_id}/{hashlib.md5(commons_file.encode()).hexdigest()}.jpg"

            post_id = posts.get(site)
            if post_id is None:
                print(f"skipped {site}: no guide post found")
                failed += 1
                continue

            if key in existing_keys:
                skipped += 1
                continue

            path = os.path.join(workdir, "photo.jpg")
            try:
                download(commons_file, path)
                width, height = jpeg_size(path)
                upload(path, key)
            except (subprocess.CalledProcessError, ValueError) as error:
                print(f"failed  {site}: {error}")
                failed += 1
                continue

            credit = f"Photo: {author}, {license_name}, via Wikimedia Commons"
            psql("""begin;
                    insert into photos (post_id, object_key, width, height, sort_order)
                    values (:'post', :'key', :'width', :'height', 1);
                    update posts set content = content || E'\\n' || :'credit'
                     where id = :'post' and position(:'credit' in content) = 0;
                    commit;""",
                 post=post_id, key=key, width=width, height=height, credit=credit)
            print(f"added   {site} ({width}x{height})")
            added += 1
            # Be polite to Wikimedia's servers.
            time.sleep(1)

    print(f"done: {added} added, {skipped} already present, {failed} failed")
    if failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
