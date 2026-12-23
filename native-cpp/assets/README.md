# Asset module contract

Assets are original Mineshaft content only. Registries define stable IDs and schema versions. Texture assets compile to bindless Texture2DArray layers with material metadata; models, sounds, structures and fonts are manifest-indexed. Every resource pack is validated and swapped at a simulation tick boundary; assets are not hot-reloaded by mutating live GPU objects.
