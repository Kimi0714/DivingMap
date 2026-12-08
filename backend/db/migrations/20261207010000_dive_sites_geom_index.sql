-- @file 20261207010000_dive_sites_geom_index.sql
-- @brief Adds a GiST expression index on dive_sites.location::geometry for viewport (bounding box) queries.

-- migrate:up

-- Queries by viewport rectangle use location::geometry && ST_MakeEnvelope(...). The existing geography
-- index does not apply to that expression, so an additional expression index is created.
create index dive_sites_location_geom_idx on dive_sites using gist ((location::geometry));

-- migrate:down

drop index dive_sites_location_geom_idx;
