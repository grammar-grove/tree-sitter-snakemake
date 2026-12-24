; Python patterns written for this grammar against the node types of tree-sitter-python 0.25.0
; (MIT, Copyright (c) 2016 Max Brunsfeld).
; Spelled out rather than inherited: "inherits" is a Neovim convention other consumers do not resolve.

((call
  function: (attribute
    object: (identifier) @_module)
  arguments: (argument_list
    .
    (string
      (string_content) @injection.content)))
  (#eq? @_module "re")
  (#set! injection.language "regex"))

; Snakemake

(wildcard
  (constraint) @injection.content
  (#set! injection.language "regex"))
