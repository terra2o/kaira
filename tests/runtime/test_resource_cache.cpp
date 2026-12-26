// SPDX-FileCopyrightText: 2026 Muhammet Taha "terra2o" Kırçalı <terra2o@protonmail.com>
// SPDX-License-Identifier: MIT

#include <kaira/runtime/resource_cache.hpp>

#include <iostream>
#include <string>

namespace
{

int g_failures = 0;

void check(bool condition, const char *message, int line)
{
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << message << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct TestTag { };

void testInsertFindAndReplace()
{
    kaira::runtime::ResourceCache<int, TestTag> cache;
    CHECK(cache.size() == 0);

    const auto h1 = cache.insert("tex_a", 10);
    CHECK(h1.isValid());
    CHECK(cache.isAlive(h1));
    CHECK(cache.size() == 1);
    CHECK(*cache.get(h1) == 10);
    CHECK(cache.find("tex_a") == h1);
    CHECK(!cache.find("missing").isValid());

    // replacing an existing key keeps the same handle and updates the value
    const auto h1Again = cache.insert("tex_a", 42);
    CHECK(h1Again == h1);
    CHECK(cache.size() == 1);
    CHECK(*cache.get(h1) == 42);
}

void testReleaseInvalidatesStaleHandle()
{
    kaira::runtime::ResourceCache<int, TestTag> cache;
    const auto h1 = cache.insert("a", 7);

    int destroyedValue = 0;
    CHECK(cache.release(h1, [&destroyedValue](int &v) {
        destroyedValue = v;
    }));
    CHECK(destroyedValue == 7);
    CHECK(cache.size() == 0);
    CHECK(!cache.isAlive(h1));
    CHECK(cache.get(h1) == nullptr);
    CHECK(!cache.find("a").isValid());

    // double release returns false
    CHECK(!cache.release(h1));

    // reusing the slot bumps generation so old handle stays invalid
    const auto h2 = cache.insert("b", 99);
    CHECK(h2.isValid());
    CHECK(h2 != h1);
    CHECK(!cache.isAlive(h1));
    CHECK(cache.get(h1) == nullptr);
    CHECK(*cache.get(h2) == 99);
}

void testClearInvokesDestroyer()
{
    kaira::runtime::ResourceCache<int, TestTag> cache;
    const auto h1 = cache.insert("x", 1);
    const auto h2 = cache.insert("y", 2);

    int sum = 0;
    cache.clear([&sum](int &v) {
        sum += v;
    });
    CHECK(sum == 3);
    CHECK(cache.size() == 0);
    CHECK(!cache.isAlive(h1));
    CHECK(!cache.isAlive(h2));
}

} // namespace

int main()
{
    testInsertFindAndReplace();
    testReleaseInvalidatesStaleHandle();
    testClearInvokesDestroyer();
    return g_failures == 0 ? 0 : 1;
}
