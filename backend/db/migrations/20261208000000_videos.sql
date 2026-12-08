-- @file 20261208000000_videos.sql
-- @brief Adds the videos table: videos attached to trip reports and the state of their ffmpeg processing.

-- migrate:up

-- Videos in trip reports. This table always exists, whether or not the backend was built with the video
-- module (scons video=1): that way the switch only decides whether the program contains the feature, and
-- turning it on or off never requires another schema change.
-- When the module is not compiled in, this table is neither read nor written.
create table videos (
    id           bigint generated always as identity primary key,
    post_id      bigint not null references posts (id) on delete cascade,
    -- Object storage key of the original file the user uploaded.
    source_key   text not null unique,
    -- pending: waiting to be processed; processing: ffmpeg is working on it; ready: playable;
    -- failed: processing failed.
    status       text not null default 'pending'
                 check (status in ('pending', 'processing', 'ready', 'failed')),
    -- The following columns are filled in once processing has finished.
    duration_ms  integer,
    width        integer,
    height       integer,
    poster_key   text,  -- poster image
    preview_key  text,  -- preview of a few seconds, played on hover
    playback_key text,  -- transcoded version for playback
    -- Reason for the failure, meant to be shown to the user.
    error        text,
    -- Number of processing attempts made so far.
    attempts     integer not null default 0,
    sort_order   integer not null default 0,
    created_at   timestamptz not null default now(),
    -- Time of the last status change; used to tell whether a job that is in processing has got stuck.
    updated_at   timestamptz not null default now()
);

create index videos_post_id_idx on videos (post_id);
-- The background job only ever looks for the few rows whose processing is not finished yet.
create index videos_queue_idx on videos (id) where status in ('pending', 'processing');

-- migrate:down

drop table videos;
