; Python patterns written for this grammar against the node types of tree-sitter-python 0.25.0
; (MIT, Copyright (c) 2016 Max Brunsfeld).
; Spelled out rather than inherited: "inherits" is a Neovim convention other consumers do not resolve.

[
  (function_definition)
  (class_definition)
  (if_statement)
  (for_statement)
  (while_statement)
  (try_statement)
  (with_statement)
  (match_statement)
  (case_clause)
  (argument_list)
  (parameters)
  (parenthesized_expression)
  (list)
  (dictionary)
  (set)
  (tuple)
  (list_comprehension)
  (dictionary_comprehension)
  (set_comprehension)
  (generator_expression)
] @indent.begin

[
  (elif_clause)
  (else_clause)
  (except_clause)
  (except_group_clause)
  (finally_clause)
  ")"
  "]"
  "}"
] @indent.branch

[
  (return_statement)
  (raise_statement)
  (pass_statement)
  (break_statement)
  (continue_statement)
] @indent.dedent

[
  (string)
  (docstring)
] @indent.auto

; Snakemake

([
  (rule_definition)
  (checkpoint_definition)
  (rule_inheritance)
  (module_definition)
  (subworkflow_definition)
  (directive)
] @indent.begin
  (#set! indent.immediate 1))

((rule_import
  "with"
  ":") @indent.begin
  (#set! indent.immediate 1))

; ; end indentation after last parameter node (no following ',')
; ; accommodate different levels of nesting
; ; see also queries/python/indents.scm: return_statement
(directive
  (directive_parameters
    [
      (_) @indent.dedent
      (_
        [
          (_)
          ")"
          "}"
          "]"
        ] .) @indent.dedent
    ]
    . ; anchor at end: no subsequent ','
    ))
