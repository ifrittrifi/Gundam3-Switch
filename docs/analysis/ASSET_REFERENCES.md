# Executable asset and resource references

## Action-file string references

A string scan of the reconstructed PE found 234 references ending in `_act.bin` or `_link.bin`. The extracted list was saved locally as `action_file_list.txt`.

Examples:

- `\\Action\\000_GUNDAM_act.bin`
- `\\Action\\000_GUNDAM_link.bin`
- `\\Action\\001_ZAKUII_CA_act.bin`
- `\\Action\\001_ZAKUII_CA_link.bin`
- `\\Action\\035_UNICORN_act.bin`

These names strongly indicate an Action resource family. Their exact internal format, archive location, and relationship to animation/motion data are not yet confirmed.

## Sound-file string references

The executable contains sound path strings such as:

- `\\Sound\\SE\\ENG\\AVC078.whd`
- `\\Sound\\SE\\ENG\\AVC078.wbd`

The paired extensions suggest a split sound-bank/data arrangement, but the exact format and runtime loading behavior still need analysis.

## Why these references matter

The executable's resource-loading code should be mapped to the archive index and payload formats. This is the most direct route to determine where action/motion resources live and how the original game interprets them.

Do not infer that every `_act.bin` file is a complete animation clip, or that `_link.bin` is a skeleton link table, until the loader and payload structure confirm it.

## Next checks

1. Locate the code that constructs or opens the Action paths.
2. Resolve relevant XEX imports and file-I/O wrappers.
3. Search the extracted archives for matching names, hashes, headers, or index keys.
4. Determine whether action data includes animation curves, state transitions, skeleton references, or other gameplay metadata.
