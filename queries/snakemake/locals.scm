; Python patterns written for this grammar against the node types of tree-sitter-python 0.25.0
; (MIT, Copyright (c) 2016 Max Brunsfeld).
; Spelled out rather than inherited: "inherits" is a Neovim convention other consumers do not resolve.

(identifier) @local.reference

[
  (module)
  (function_definition)
  (class_definition)
  (lambda)
  (list_comprehension)
  (dictionary_comprehension)
  (set_comprehension)
  (generator_expression)
] @local.scope

((function_definition
  name: (identifier) @local.definition.function)
  (#set! definition.function.scope "parent"))

((class_definition
  name: (identifier) @local.definition.type)
  (#set! definition.type.scope "parent"))

(parameters (identifier) @local.definition.parameter)
(lambda_parameters (identifier) @local.definition.parameter)
(default_parameter name: (identifier) @local.definition.parameter)
(typed_parameter (identifier) @local.definition.parameter)
(typed_default_parameter name: (identifier) @local.definition.parameter)
(parameters (list_splat_pattern (identifier) @local.definition.parameter))
(parameters (dictionary_splat_pattern (identifier) @local.definition.parameter))

(assignment left: (identifier) @local.definition.var)
(assignment left: (pattern_list (identifier) @local.definition.var))
(assignment left: (tuple_pattern (identifier) @local.definition.var))
(for_statement left: (identifier) @local.definition.var)
(for_in_clause left: (identifier) @local.definition.var)
(named_expression name: (identifier) @local.definition.var)
(as_pattern alias: (as_pattern_target (identifier) @local.definition.var))

(import_statement name: (dotted_name . (identifier) @local.definition.import))
(import_from_statement name: (dotted_name (identifier) @local.definition.import))
(aliased_import alias: (identifier) @local.definition.import)

; Snakemake

(rule_definition
  name: (identifier) @local.definition.type) @local.scope

(rule_inheritance alias: (as_pattern_target) @local.definition.type) @local.scope

(checkpoint_definition
  name: (identifier) @local.definition.type) @local.scope

(module_definition
  name: (identifier) @local.definition.type) @local.scope

(subworkflow_definition
  name: (identifier) @local.definition.type) @local.scope

; use rule A from X
(rule_import (rule_import_list (identifier) @local.definition.import) . module_name: (identifier) .) @local.scope

; use rule A from X as A_fromX
; use rule A from X as *_fromX
; use rule * from X as *_fromX
(rule_import alias: (as_pattern_target) @local.definition.import . ) @local.scope

; use rule A from X with:
(rule_import (rule_import_list (identifier) @local.definition.type) .  module_name: (identifier) . "with") @local.scope

; use rule A from X as Y with:
(rule_import alias: (as_pattern_target) @local.definition.type "with") @local.scope
