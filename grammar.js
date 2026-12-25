const PYTHON = require("./grammar/python").default;
const GLOBAL_DIRECTIVES = [
  "conda",
  "configfile",
  "container",
  "containerized",
  "envvars",
  "include",
  "inputflags",
  "outputflags",
  "pathvars",
  "pepfile",
  "pepschema",
  "report",
  "resource_scopes",
  "scattergather",
  "singularity",
  "wildcard_constraints",
  "workdir",
];

// Words that start a Snakemake construct and are plain names everywhere else.
const KEYWORD_NAMES = [
  ...GLOBAL_DIRECTIVES,
  "checkpoint",
  "localrules",
  "module",
  "onerror",
  "onstart",
  "onsuccess",
  "rule",
  "ruleorder",
  "storage",
  "subworkflow",
  "use",
];

module.exports = grammar(PYTHON, {
  // For reference, see:
  // https://snakemake.readthedocs.io/en/stable/snakefiles/writing_snakefiles.html#grammar
  // However, the grammar described therein is incomplete.
  name: "snakemake",

  externals: ($, original) =>
    original.concat([
      // Define flags to distinguish regular strings from wildcard strings
      $._ALLOW_WC_DEF,
      $._ALLOW_WC_INTERP,
      $._DISALLOW_WC,
      $._WILDCARD_DEF_OPEN,
      $._WILDCARD_INTERP_OPEN,
      $._IN_DIRECTIVE_PARAMETERS, // this is a sentinel token and is never emitted
      // Zero-width marks: where the body of `run:` or `on...:` starts, and, inside one, a line such
      // as `report: str` that is a Python annotation although it starts with a directive name.
      $._PYTHON_BODY_START,
      $._PYTHON_ANNOTATION,
    ]),

  inline: ($, original) =>
    original.concat([$._simple_directive, $._rule_directive, $._module_directive, $._subworkflow_directive]),

  rules: {
    // Directive names stay ordinary identifiers in statements such as `report = f()` in a `run:` block.
    keyword_identifier: ($, original) => choice(original, prec(-3, alias(choice(...KEYWORD_NAMES), $.identifier))),

    _compound_statement: ($, original) => choice(original, $._compound_directive),

    _statement: ($, original) => choice(original, $._simple_directive, $.rule_import),

    _simple_statement: ($, original) => choice(original, seq($._PYTHON_ANNOTATION, $.expression_statement)),

    _simple_directive: ($) =>
      alias(
        choice(
          $._simple_directive_wc_none,
          $._simple_directive_block,
          $.localrules_directive,
          $.ruleorder_directive,
          $.storage_directive,
        ),
        $.directive,
      ),

    // The $._newline separator is important to resolve ambiguities between
    // string and concatenated string within rules/modules
    _docstring: ($) => seq(choice($.string, $.concatenated_string), $._newline),

    _simple_directive_wc_none: ($) =>
      new_directive(choice(...GLOBAL_DIRECTIVES), "arguments", $._directive_parameters_wc_none),

    _simple_directive_block: ($) =>
      seq(field("name", choice("onerror", "onstart", "onsuccess")), ":", $._PYTHON_BODY_START, field("body", $._suite)),

    localrules_directive: ($) => new_directive("localrules", "arguments", $._directive_parameters_identifiers),
    ruleorder_directive: ($) => new_directive("ruleorder", "arguments", $._directive_parameters_ruleorder),

    // `storage:` or `storage name:`
    storage_directive: ($) =>
      seq(
        field("name", "storage"),
        optional(field("tag", $.identifier)),
        ":",
        field("arguments", $._directive_parameters_wc_none),
      ),

    _compound_directive: ($) =>
      choice(
        $.rule_definition,
        $.checkpoint_definition,
        $.rule_inheritance,
        $.module_definition,
        $.subworkflow_definition,
      ),

    rule_definition: ($) => seq("rule", optional(field("name", $.identifier)), ":", field("body", $._rule_suite)),

    checkpoint_definition: ($) =>
      seq("checkpoint", optional(field("name", $.identifier)), ":", field("body", $._rule_suite)),

    rule_import: ($) =>
      prec.right(
        seq(
          "use",
          "rule",
          choice($.wildcard_import, $.rule_import_list),
          "from",
          field("module_name", $.identifier),
          optional(seq("exclude", $.rule_exclude_list)),
          optional(seq("as", field("alias", alias($._rule_import_as_pattern_target, $.as_pattern_target)))),
          optional(seq("with", ":", field("body", $._rule_suite))),
        ),
      ),

    rule_import_list: ($) => choice(prec.right(commaSep1($.identifier)), seq("(", commaSep1($.identifier), ")")),

    // as of snakemake 8.4.8, a parenthesized rule exclude list is
    // invalid (as opposed to a parenthesized rule import list)
    rule_exclude_list: ($) => prec.right(commaSep1($.identifier)),

    _rule_import_as_pattern_target: ($) => /[_*\p{XID_Start}][_*\p{XID_Continue}]*/,

    rule_inheritance: ($) =>
      seq(
        "use",
        "rule",
        field("name", $.identifier),
        "as",
        field("alias", alias($.identifier, $.as_pattern_target)),
        "with",
        ":",
        field("body", $._rule_suite),
      ),

    // analogous to tree-sitter-python: _suite
    _rule_suite: ($) => choice(seq($._indent, $.rule_body), $._newline),

    // analogous to tree-sitter-python: block
    rule_body: ($) => seq(repeat(choice($._docstring, $._rule_directive)), $._dedent),

    // Directives which can appear in rule definitions
    _rule_directive: ($) =>
      alias(
        choice(
          $._rule_directive_wc_def,
          $._rule_directive_wc_interp,
          $._rule_directive_wc_none,
          $._rule_directive_block,
        ),
        $.directive,
      ),

    // Rule directives with wildcard definitions
    _rule_directive_wc_def: ($) =>
      new_directive(
        choice("benchmark", "conda", "input", "log", "output"),
        "arguments",
        $._directive_parameters_wc_def,
      ),

    // Rule directives with wildcard interpolations
    _rule_directive_wc_interp: ($) =>
      new_directive(choice("message", "notebook", "script", "shell"), "arguments", $._directive_parameters_wc_interp),

    // Rule directives without wildcards
    _rule_directive_wc_none: ($) =>
      new_directive(
        choice(
          "cache",
          "container",
          "containerized",
          "cwl",
          "default_target",
          "envmodules",
          "group",
          "handover",
          "localrule",
          "name",
          "params",
          "pathvars",
          "priority",
          "resources",
          "retries",
          "shadow",
          "singularity",
          "software",
          "template_engine",
          "threads",
          "wildcard_constraints",
          "wrapper",
        ),
        "arguments",
        $._directive_parameters_wc_none,
      ),

    // Rule directives with code blocks
    _rule_directive_block: ($) => seq(field("name", "run"), ":", $._PYTHON_BODY_START, field("body", $._suite)),

    // The name may instead be given by a `name:` directive in the body.
    module_definition: ($) => seq("module", optional(field("name", $.identifier)), ":", field("body", $.module_body)),

    // Removed in Snakemake 8, still found in older workflows.
    subworkflow_definition: ($) =>
      seq("subworkflow", field("name", $.identifier), ":", field("body", alias($._subworkflow_body, $.module_body))),

    _subworkflow_body: ($) =>
      choice(seq($._indent, repeat(choice($._docstring, $._subworkflow_directive)), $._dedent), $._newline),

    _subworkflow_directive: ($) => alias(choice($._subworkflow_directive_wc_none), $.directive),

    _subworkflow_directive_wc_none: ($) =>
      new_directive(choice("configfile", "snakefile", "workdir"), "arguments", $._directive_parameters_wc_none),

    module_body: ($) =>
      choice(seq($._indent, repeat(choice($._docstring, $._module_directive)), $._dedent), $._newline),

    _module_directive: ($) => alias(choice($._module_directive_wc_none), $.directive),

    // Module directives without wildcards
    _module_directive_wc_none: ($) =>
      new_directive(
        choice(
          "config",
          "meta_wrapper",
          "name",
          "pathvars",
          "prefix",
          "replace_prefix",
          "skip_validation",
          "snakefile",
        ),
        "arguments",
        $._directive_parameters_wc_none,
      ),

    // DIRECTIVE PARAMETERS
    //
    // Directives can receive parameters
    // -1- on a single line:
    //      input: "x", "y"
    // -2- on a line, followed by an indented block:
    //      input: "x",
    //          "y",
    //          "y"
    // -3- in an indented block:
    //      input:
    //          "x",
    //          "y"
    //
    // All of these should be contained in a node (directive_parameters)
    // The current way of defining two separate rules for each type of
    // parameter collection is cumbersome.
    // However, generating a choice rule and aliasing the whole thing as
    // (directive_parameter) is not ideal, because it includes stray
    // whitespace for option -3- (it includes the $._indent token).
    // Aliasing the individual subrules in a function and returning a
    // combination also does not work because then (directive_parameters)
    // nodes are being generated, one for each parameter, and not one node
    // for all parameters as a whole.
    // This can only be avoided by explicitly defining the individual
    // subrules before ($._..1/2, see below) and then aliasing those.

    // Parameters for directives which do not support wildcards
    _directive_parameters1: ($) => directiveParametersBlockOnly($, $._directive_parameter),
    _directive_parameters2: ($) => directiveParametersLineAndBlock($, $._directive_parameter),
    _directive_parameters_wc_none: ($) =>
      combineDirectiveParameters($, $._directive_parameters1, $._directive_parameters2),

    // Parameters for directives which allow *definition* of wildcards
    _directive_parameters_wc_def: ($) => seq($._ALLOW_WC_DEF, $._directive_parameters_wc_none, $._DISALLOW_WC),

    // Parameters for directives which allow *interpolation* of wildcards
    _directive_parameters_wc_interp: ($) => seq($._ALLOW_WC_INTERP, $._directive_parameters_wc_none, $._DISALLOW_WC),

    // Identifier list (for localrules)
    _directive_parameters_identifiers1: ($) => directiveParametersBlockOnly($, $.identifier),
    _directive_parameters_identifiers2: ($) => directiveParametersLineAndBlock($, $.identifier),
    _directive_parameters_identifiers: ($) =>
      combineDirectiveParameters($, $._directive_parameters_identifiers1, $._directive_parameters_identifiers2),

    // Identifier comparisons (for ruleorder)
    __directive_parameters_ruleorder: ($) => seq($.identifier, optional(repeat1(seq(">", $.identifier)))),
    _directive_parameters_ruleorder: ($) => alias($.__directive_parameters_ruleorder, $.directive_parameters),

    _directive_parameter: ($) =>
      choice(
        $.expression,
        $.keyword_argument,
        $.list_splat,
        $.dictionary_splat,
        // `input: "{x}".format(x=x) for x in NAMES`, without the parentheses of a generator.
        alias($._bare_generator, $.generator_expression),
      ),

    _bare_generator: ($) => seq(field("body", $.expression), $._comprehension_clauses),

    // STRINGS
    string: ($) => seq($.string_start, repeat(choice($.interpolation, $.wildcard, $.string_content)), $.string_end),

    // The WILDCARD_DEF_OPEN and WILDCARD_INTERP_OPEN tokens are emitted by
    // the external scanner upon encountering an opening bracket for
    // definition/interpolation wildcard string, respectively, depending on
    // whether wildcards are allowed in the current context
    // (ALLOW_WC/DISALLOW_WC) to disambiguate wildcards from f string
    // interpolations.
    _wildcard_definition: ($) =>
      seq($._WILDCARD_DEF_OPEN, "{", $._wildcard_name, optional(seq(",", $.constraint)), "}"),

    // Flags to treat wildcard interpolations specially
    // `q` quotes elements that contain whitespace; anything else is a Python format specification.
    flag: ($) => choice("q", token(prec(-1, /[^{}"'\n]+/))),

    _wildcard_interpolation: ($) =>
      seq(
        $._WILDCARD_INTERP_OPEN,
        "{",
        choice($._wildcard_name, $.attribute, $.subscript),
        optional(seq(":", $.flag)),
        "}",
      ),

    _wildcard_name: ($) => choice($.identifier, $.keyword_identifier),

    wildcard: ($) => choice($._wildcard_definition, $._wildcard_interpolation),

    constraint: ($) => /([^{}]|(\{\d+\}))+/,
  },
});

function commaSep1(rule, sep_trail = true) {
  return sep1(rule, ",", sep_trail);
}

function sep1(rule, separator, sep_trail = true) {
  if (sep_trail) {
    return seq(rule, repeat(seq(separator, rule)), optional(separator));
  }
  return seq(rule, repeat(seq(separator, rule)));
}

function directiveParametersBlockOnly($, parameter_rules) {
  parameter_rules = choice(parameter_rules, $._IN_DIRECTIVE_PARAMETERS);
  return seq(parameter_rules, repeat(seq(",", parameter_rules)), optional(","), $._dedent);
}

function directiveParametersLineAndBlock($, parameter_rules) {
  parameter_rules = choice(parameter_rules, $._IN_DIRECTIVE_PARAMETERS);
  let rules = seq(parameter_rules, repeat(seq(",", parameter_rules)));
  let line = seq(rules, optional(","), $._newline);
  let lineAndblock = seq(rules, ",", $._indent, rules, optional(","), $._dedent);
  return choice(line, lineAndblock, $._newline);
}

function combineDirectiveParameters($, blockOnly, lineAndBlock) {
  return choice(seq($._indent, alias(blockOnly, $.directive_parameters)), alias(lineAndBlock, $.directive_parameters));
}

function new_directive(name, body_name, parameters) {
  return seq(field("name", name), ":", field(body_name, parameters));
}
