# Upstream bootstrap fix

The bootstrap script now explicitly checks out the pinned commit even when a clone initially resolves to that same commit, ensuring the full working tree is materialized before Android asset packaging.
