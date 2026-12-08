-- @file seed_demo.sql
-- @brief Fake data for demonstrating map clustering: 300 random dive sites around New Zealand's North Island.
--
-- Fake data for demonstrating the clustering effect: 300 dive sites scattered at random around the North
-- Island of New Zealand, some of them with a few trip reports. The coordinates are random and many fall on
-- land; the data is only for looking at the cluster circles. Safe to run repeatedly: if it has been
-- imported before, it is skipped.
--
-- Import:
--   docker compose exec -T db psql -U divingmap -d divingmap < backend/db/seed_demo.sql
-- Remove (the dive sites and the trip reports all belong to the demo user; delete the trip reports and the
-- dive sites first, then the user):
--   docker compose exec -T db psql -U divingmap -d divingmap -c "delete from dive_sites where created_by = (select id from users where email = 'demo@divingmap.invalid'); delete from users where email = 'demo@divingmap.invalid'"

do $$
declare
    demo_id bigint;
begin
    if exists (select 1 from users where email = 'demo@divingmap.invalid') then
        raise notice '演示数据已存在，跳过';
        return;
    end if;

    -- The password hash is deliberately written in an invalid format, so this account cannot log in.
    insert into users (email, password_hash, nickname)
    values ('demo@divingmap.invalid', '!', '演示数据')
    returning id into demo_id;

    -- Fix the random seed so that the generated data is the same every time.
    perform setseed(0.42);

    insert into dive_sites (name, location, country, created_by)
    select '演示潜点 ' || n,
           ST_SetSRID(ST_MakePoint(172.5 + random() * 6.5, -41.0 + random() * 7.0), 4326)::geography,
           'NZ',
           demo_id
      from generate_series(1, 300) as n;

    -- About 40% of the dive sites have trip reports, 1 to 6 each.
    insert into posts (site_id, user_id, title, content, dive_date)
    select s.id,
           demo_id,
           '示例游记 ' || k,
           '这是自动生成的示例内容。',
           current_date - (random() * 365)::int
      from (select id, random() as pick, 1 + floor(random() * 6)::int as posts
              from dive_sites
             where created_by = demo_id) as s
     cross join lateral generate_series(1, s.posts) as k
     where s.pick < 0.4;
end
$$;
