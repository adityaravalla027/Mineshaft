# Upstream Git object formats

Mineshaft's repository uses SHA-256 Git objects. Luanti and VoxeLibre upstream repositories use SHA-1. The bootstrap explicitly clones and verifies upstream checkouts as SHA-1 so the root repository's global Git setting cannot contaminate them.
