-- @file 20261207000000_init.sql
-- @brief Initial schema: PostGIS, users, dive sites, "visited" marks, trip reports and their photos.

-- migrate:up

create extension if not exists postgis;

create table users (
    id            bigint generated always as identity primary key,
    email         text not null unique,
    password_hash text not null,
    nickname      text not null,
    created_at    timestamptz not null default now()
);

-- Dive sites
create table dive_sites (
    id         bigint generated always as identity primary key,
    name       text not null,
    location   geography(Point, 4326) not null,
    country    text,
    created_by bigint references users (id) on delete set null,
    created_at timestamptz not null default now()
);

create index dive_sites_location_idx on dive_sites using gist (location);

-- "Visited" marks: at most one per user per dive site
create table visits (
    user_id    bigint not null references users (id) on delete cascade,
    site_id    bigint not null references dive_sites (id) on delete cascade,
    visited_at date,
    created_at timestamptz not null default now(),
    primary key (user_id, site_id)
);

-- Trip reports
create table posts (
    id          bigint generated always as identity primary key,
    site_id     bigint not null references dive_sites (id) on delete cascade,
    user_id     bigint not null references users (id) on delete cascade,
    title       text not null,
    content     text not null default '',
    dive_date   date,
    max_depth_m numeric(5, 1) check (max_depth_m >= 0),
    visibility  text not null default 'public' check (visibility in ('public', 'private')),
    created_at  timestamptz not null default now()
);

create index posts_site_id_idx on posts (site_id);
create index posts_user_id_idx on posts (user_id);

create table photos (
    id         bigint generated always as identity primary key,
    post_id    bigint not null references posts (id) on delete cascade,
    object_key text not null,
    width      integer,
    height     integer,
    sort_order integer not null default 0
);

create index photos_post_id_idx on photos (post_id);

-- migrate:down

drop table photos;
drop table posts;
drop table visits;
drop table dive_sites;
drop table users;
