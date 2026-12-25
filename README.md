# tree-sitter-snakemake

[![CI](https://github.com/grammar-grove/tree-sitter-snakemake/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-snakemake/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for Snakemake, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Forked from [osthomas/tree-sitter-snakemake](https://github.com/osthomas/tree-sitter-snakemake) and detached from its fork network. Upstream changes are
merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced commit.

`grammar/python.js` is the Python grammar that Snakemake extends, vendored from our tree-sitter-python by
`mise run grammars:sync` in the polyrepo so that generating needs no packages. Do not edit it; change `grammar.js`. `src/scanner.c` is that grammar's scanner
with the wildcard handling added, so port its scanner changes by hand when the base is raised.

## Use

This grammar is consumed by [tree-sitter-language-pack](https://github.com/xberg-io/tree-sitter-language-pack), which
pins it by commit. Versions are GitHub tags and releases; it is not published to any package registry. To release, raise
`metadata.version` in `tree-sitter.json`: CI tags it once the checks pass on `main`.

## Known limitations

- `subworkflow` blocks were removed in Snakemake 8 and do not parse; use `module`.
- A line in Python code, such as a `run:` block, that starts with a directive name followed by `:` is read as that
  directive. Snakemake reads it the same way outside `run:`.
- Rule, module and `use rule` bodies are not checked for which directive values or combinations Snakemake allows.
- Python syntax follows [Grammar Grove's tree-sitter-python](https://github.com/grammar-grove/tree-sitter-python) and
  shares its limitations.

## Develop

Install [mise](https://mise.jdx.dev) and a C compiler, then:

```sh
mise install
mise run test     # generate the parser and run the tests
mise run verify   # the extra checks CI runs
mise run lint
mise run format
```

Change `grammar.js` and add a case under `test/corpus/` for every fix. Never rewrite published history: downstream
pins commits by SHA.

## License

[MIT](LICENSE), with the upstream authors' copyright retained.
