; Python patterns written for this grammar against the node types of tree-sitter-python 0.25.0
; (MIT, Copyright (c) 2016 Max Brunsfeld).
; Spelled out rather than inherited: "inherits" is a Neovim convention other consumers do not resolve.

[
  (function_definition)
  (class_definition)
  (decorated_definition)
  (if_statement)
  (for_statement)
  (while_statement)
  (try_statement)
  (with_statement)
  (match_statement)
  (case_clause)
  (argument_list)
  (parameters)
  (list)
  (dictionary)
  (set)
  (tuple)
  (string)
  (docstring)
] @fold

; Snakemake

[
  (rule_definition)
  (rule_inheritance)
  (module_definition)
  (subworkflow_definition)
  (checkpoint_definition)
] @fold
