# Upstream Git compatibility

The bootstrap uses ordinary Git clone so Git can negotiate the upstream repository's native SHA-1 object format. It then checks `git rev-parse --show-object-format` and refuses to proceed unless the checkout is SHA-1 and at the pinned commit.
