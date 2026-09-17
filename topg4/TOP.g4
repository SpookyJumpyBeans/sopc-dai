grammar TOP;
// Grammar for TOP: Typed Ownership Programming language.
// Extended from Moeller and Schwartzbach's TIP with ownership, algebraic sum types, and case expressions.

////////////////////// TOP Programs ////////////////////////// 

program : (typeDecl | function)+
;

function : nameDeclaration 
           '(' (nameDeclaration (',' nameDeclaration)*)? ')'
           '{' (declaration*) (statement*) returnStmt '}' 
;

////////////////////// TOP Type Declarations ////////////////////////// 

// Sum type declarations (top-level only).
// Type names and constructor names must begin with an uppercase letter (CONID).
typeDecl : KTYPE CONID '=' sumVariant ('|' sumVariant)* ';' ;

sumVariant : CONID ('(' nameDeclaration (',' nameDeclaration)* ')')? ;

////////////////////// TOP Declarations ///////////////////////// 

declaration : KVAR nameDeclaration (',' nameDeclaration)* ';' ;

nameDeclaration : IDENTIFIER ;

////////////////////// TOP Expressions ////////////////////////// 

// Expressions in TOP are ordered to capture precedence.
// We adopt the C convention that orders operators as:
//   postfix, unary, multiplicative, additive, relational, and equality 
//
// NB: # creates rule label that can be accessed in visitor
//
// ANTLR4 can automatically refactor direct left-recursion so we
// place all recursive rules as options in a single rule.  This
// means that we have some complex rules here that might otherwise
// be separated out, e.g., funAppExpr, and that we can't factor out
// other useful concepts, e.g., defining a rule for the subset of
// expressions that can be used as an l-value.  We prefer a clean 
// grammar, which simplifies AST construction, and work around these
// issues elsewhere in the compiler, e.g.,  introducing an assignable expr
// weeding pass. 
//
// SOP adds sequence indexing, slicing, length, sequence literals and lambdas.
// Their placement in this rule IS the precedence decision:
//
//   indexExpr and sliceExpr are POSTFIX, so they sit beside funAppExpr at the
//   tightest level.  f(s)[1] is therefore (f(s))[1] and s[0][1] is (s[0])[1],
//   left-associatively, exactly as chained calls already are.
//
//   lengthExpr is a UNARY PREFIX operator, so it sits with '*' and '&', one
//   level looser than postfix.  #s[0] therefore parses as #(s[0]) and NOT as
//   (#s)[0].  This introduces no new convention: it is the same relationship
//   the grammar already gives *p(), which the existing "fun app higher
//   precedence than deref" parser test pins.
//
//   indexExpr and sliceExpr are separate alternatives, not one rule with an
//   optional ':', because Deliverable 1 requires an index and a slice to yield
//   DIFFERENT parse structures.  ANTLR4's adaptive prediction separates them by
//   lookahead: s[0] cannot match sliceExpr (no ':'), and s[0:1] cannot match
//   indexExpr (']' does not follow the first expr).
//
//   seqExpr and lambdaExpr are primaries.  A lambda's body is a full `expr`,
//   so the body extends as far as it can -- (x) => x + 1 has body x + 1, not
//   ((x) => x) + 1 -- and lambdas nest to the right: (x) => (y) => x + y.
//   Requiring at least one nameDeclaration is what rejects () => 5, and making
//   the body an expr (not a statement) is what rejects (x) => { return x; }.
//
expr : expr '(' (expr (',' expr)*)? ')' 	#funAppExpr
     | expr '[' expr ']'			#indexExpr
     | expr '[' expr? ':' expr? ']'		#sliceExpr
     | '#' expr					#lengthExpr
     | '*' expr 				#deRefExpr
     | SUB NUMBER				#negNumber
     | '&' expr					#refExpr
     | expr op=(MUL | DIV) expr 		#multiplicativeExpr
     | expr op=(ADD | SUB) expr 		#additiveExpr
     | expr op=GT expr 				#relationalExpr
     | expr op=(EQ | NE) expr 			#equalityExpr
     | CONID '(' expr (',' expr)* ')'		#sumCtorExprWithArgs
     | CONID					#sumCtorExprNoArgs
     | '[' (expr (',' expr)*)? ']'		#seqExpr
     | '(' nameDeclaration (',' nameDeclaration)* ')' FATARROW expr	#lambdaExpr
     | IDENTIFIER				#varExpr
     | NUMBER					#numExpr
     | KINPUT					#inputExpr
     | KALLOC expr				#allocExpr
     | '(' expr ')'				#parenExpr
;

////////////////////// TOP Statements ////////////////////////// 

// NOTE: returnStmt is deliberately NOT a statement.  A 'return' may appear only
// as a function's mandatory final statement (see the function rule); there is no
// nested or early-return form in TOP, so nested returns fail to parse.
statement : blockStmt
    | assignStmt
    | whileStmt
    | forStmt
    | ifStmt
    | outputStmt
    | errorStmt
    | caseStmt
;

assignStmt : expr '=' expr ';' ;

blockStmt : '{' (statement*) '}' ;

whileStmt : KWHILE '(' expr ')' statement ;

// SOP iteration.  Ranges are deliberately NOT expressions: '..' appears only
// here, which is what makes `x = 1 .. 5;` a parse error while
// `for (i : 1 .. 5)` is legal.  Writing the range as a `rangeExpr` alternative
// of `expr` would have made both legal, and the catalog requires the former to
// be rejected.
//
// The two forms are separate labelled alternatives rather than one rule with an
// optional range tail, so that iterating a range and iterating a sequence yield
// distinguishable parse structures for Deliverables 2-4.
//
// `(KBY expr)?` is optional and NOT repeated, which is what rejects
// `for (i : 1 .. 5 by 2 by 3)`.
//
// forEachStmt accepts any expr as its subject, including `&s`, because whether
// the subject denotes a sequence is a typing question and this deliverable does
// not type-check.
forStmt : KFOR '(' nameDeclaration ':' expr KRANGE expr (KBY expr)? ')' statement	#forRangeStmt
        | KFOR '(' nameDeclaration ':' expr ')' statement				#forEachStmt
;

ifStmt : KIF '(' expr ')' statement (KELSE statement)? ;

outputStmt : KOUTPUT expr ';'  ;

errorStmt : KERROR expr ';'  ;

returnStmt : KRETURN expr ';'  ;

// TOP case statement (pattern-match on sum type)
caseStmt : KCASE expr KOF '{' caseArm+ '}' ;
caseArm  : CONID ('(' pattern (',' pattern)* ')')? ARROW statement ;

// Patterns appear in case-arm payloads and may be nested.
pattern
    : KWILDCARD                                                     // wildcard
    | CONID '(' pattern (',' pattern)* ')'                          // ctor with payload
    | CONID                                                         // no-arg ctor
    | IDENTIFIER                                                    // variable binding
    ;

////////////////////// TOP Lexicon ////////////////////////// 

// By convention ANTLR4 lexical elements use all caps

MUL : '*' ;
DIV : '/' ;
ADD : '+' ;
SUB : '-' ;
GT  : '>' ;
EQ  : '==' ;
NE  : '!=' ;

// SOP operator tokens.
//
// KRANGE must be declared before NUMBER only for readability; the lexer picks
// the longest match regardless, so `1..5` lexes as NUMBER '..' NUMBER and needs
// no surrounding whitespace.  (TOP has no floating-point literals, so '..'
// can never be part of a number.)
//
// FATARROW does not collide with '=' (assignment) or EQ ('=='): all three are
// distinct strings and maximal munch selects '=>' over '=' unambiguously.  It
// is a separate token from the existing ARROW ('->'), which case arms use.
KRANGE   : '..' ;
FATARROW : '=>' ;

NUMBER : [0-9]+ ;

// TOP keywords
KALLOC  : 'alloc' ;
KINPUT  : 'input' ;
KWHILE  : 'while' ;
KIF     : 'if' ;
KELSE   : 'else' ;
KVAR    : 'var' ;
KRETURN : 'return' ;
KOUTPUT : 'output' ;
KERROR  : 'error' ;
KTYPE   : 'type' ;
KCASE   : 'case' ;
KOF     : 'of' ;

// SOP keywords.  Both must precede IDENTIFIER (as all keywords here do) so that
// `for` and `by` lex as keywords rather than identifiers.
//
// This is a deliberate, narrowing change to the lexicon: a TOP program that
// used `for` or `by` as a variable or function name is no longer a legal SOP
// program.  No existing TOP test or system program does so, so no regression
// results; the trade is worth it because the alternative -- a contextual
// keyword -- would make `for` ambiguous at the start of a statement.
KFOR    : 'for' ;
KBY     : 'by' ;

// Excluded keywords: reserved so their use is a clear parse error, not silently
// treated as an identifier. TOP has no null.
KNULL	: 'null' ;

// TOP operator tokens (must precede SUB so maximal-munch applies)
ARROW   : '->' ;

// Constructor/type identifiers must begin with an uppercase letter.
// CONID must precede IDENTIFIER so ANTLR4 assigns uppercase-starting words
// to CONID via the first-match rule.
CONID : [A-Z][a-zA-Z0-9_]* ;

// KWILDCARD must precede IDENTIFIER: the single underscore `_` is the wildcard
// pattern and must not be lexed as an IDENTIFIER.
KWILDCARD : '_' ;

// Identifier case is enforced lexically: user identifiers begin with a
// lowercase letter.  Uppercase-first words are CONID (type/constructor names);
// a leading underscore is reserved for compiler-synthesized names (e.g. the
// synthetic functions and temporaries a desugaring pass introduces, which are
// constructed after parsing and never lexed).  This replaces the redundant
// CheckConstructorCase weeding pass.
IDENTIFIER : [a-z][a-zA-Z0-9_]* ;

// ANTLR4 has a nice mechanism for specifying the characters that should
// skipped during parsing.  You write "-> skip" after the pattern and
// let ANTLR4s pattern matching do the rest.

// Ignore whitespace
WS : [ \t\n\r]+ -> skip ;

// This does not handle nested block comments.
BLOCKCOMMENT: '/*' .*? '*/' -> skip ;

COMMENT : '//' ~[\n\r]* -> skip ;
