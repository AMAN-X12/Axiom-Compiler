// Axiom - TABLE-DRIVEN LL(1) PARSER (non-recursive, explicit stack)
//
//   build:   g++ -std=c++17 ll1parser.cpp -o ll1
//   run:     ./ll1 valid.axm            (add  --tree  and/or  --trace)
//            ./ll1                      (interactive menu)
//
// Pipeline:   Lexer (lexer.cpp)  ->  LL(1) table-driven parser (this file)
//
// How it works (the classic textbook algorithm):
//   1. FIRST and FOLLOW sets are worked out from the grammar (Axiom_First_Follow_Table.pdf).
//   2. From FIRST and FOLLOW the parsing table  M[NonTerminal][Terminal] = production  is built.
//      FIRST / FOLLOW / table are HARD-CODED in this file (see "HARD-CODED GRAMMAR DATA"),
//      so nothing is computed when the program starts.
//   3. The parser keeps a STACK of grammar symbols. Let X = top of stack, a = lookahead:
//        X = terminal     : X == a  -> pop, advance.   Otherwise error.
//        X = non-terminal : M[X][a] exists -> pop X, push the production's right side
//                           (in reverse order, so the first symbol ends up on top).
//        X = $            : a == $ -> ACCEPT.
//   4. Errors use PANIC-MODE recovery with the FOLLOW sets ("sync/pop" cells of the table):
//        - terminal on top does not match   -> report it, pop it (as if it had been there)
//        - empty cell, a in FOLLOW(X)       -> report it, pop X          (sync)
//        - empty cell, a not in FOLLOW(X)   -> report it, skip token a
//      Lexical AND syntax errors are all reported in one run.
#include "lexer.cpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
using namespace std;

// ================================================================ HARD-CODED GRAMMAR DATA
// Everything in this section was produced from Axiom_First_Follow_Table.pdf (FIRST sets, FOLLOW sets and the
// LL(1) parsing table) and is written out here by hand-off, so the program does NOT compute anything at start-up.
//
//   PRODS    the numbered productions of the grammar
//   NULLABLE non-terminals whose FIRST set contains ε
//   FIRST    FIRST sets   (ε is not stored in the sets; it is the NULLABLE list)
//   FOLLOW   FOLLOW sets
//   M        THE LL(1) TABLE:  M[non-terminal][terminal] = production number (index into PRODS)
//            a missing cell is an error; if the terminal is in FOLLOW(non-terminal) it is a "sync/pop" cell
//
// Rule used to fill M:  A -> alpha goes into M[A][a] for every a in FIRST(alpha),
//                       and also for every a in FOLLOW(A) when alpha can be empty (ε).

struct Prod { string lhs; vector<string> rhs; };          // empty rhs = epsilon

// ---------------------------------------------------------------- productions
vector<Prod> prods = {
    /*  0*/ {"Program", {"UseList", "ItemList"}},
    /*  1*/ {"UseList", {"UseDecl", "UseList"}},
    /*  2*/ {"UseList", {}},   // ε
    /*  3*/ {"UseDecl", {"USE", "HEADER"}},
    /*  4*/ {"ItemList", {"Item", "ItemList"}},
    /*  5*/ {"ItemList", {}},   // ε
    /*  6*/ {"Item", {"Type", "ItemTail"}},
    /*  7*/ {"Item", {"StructDecl"}},
    /*  8*/ {"ItemTail", {"func", "ID", "(", "Params", ")", "Block"}},
    /*  9*/ {"ItemTail", {"mainClass", "(", ")", "Block"}},
    /* 10*/ {"StructDecl", {"make", "ID", "[", "FieldList", "]", ";;"}},
    /* 11*/ {"FieldList", {"Type", "ID", ";;", "FieldList"}},
    /* 12*/ {"FieldList", {}},   // ε
    /* 13*/ {"Params", {"Param", "ParamsTail"}},
    /* 14*/ {"Params", {}},   // ε
    /* 15*/ {"ParamsTail", {",", "Param", "ParamsTail"}},
    /* 16*/ {"ParamsTail", {}},   // ε
    /* 17*/ {"Param", {"Type", "ID"}},
    /* 18*/ {"Type", {"number"}},
    /* 19*/ {"Type", {"dottednumber"}},
    /* 20*/ {"Type", {"char"}},
    /* 21*/ {"Type", {"flag"}},
    /* 22*/ {"Type", {"word"}},
    /* 23*/ {"Type", {"non"}},
    /* 24*/ {"Type", {"vector", "<", "Type", ">"}},
    /* 25*/ {"Type", {"align", "<", "Type", ">"}},
    /* 26*/ {"Type", {"pair", "<", "Type", ",", "Type", ">"}},
    /* 27*/ {"Type", {"join", "<", "Type", "TypeTail", ">"}},
    /* 28*/ {"TypeTail", {",", "Type", "TypeTail"}},
    /* 29*/ {"TypeTail", {}},   // ε
    /* 30*/ {"Block", {"[", "StmtList", "]"}},
    /* 31*/ {"StmtList", {"Stmt", "StmtList"}},
    /* 32*/ {"StmtList", {}},   // ε
    /* 33*/ {"Stmt", {"VarDecl"}},
    /* 34*/ {"Stmt", {"IdStmt"}},
    /* 35*/ {"Stmt", {"IfStmt"}},
    /* 36*/ {"Stmt", {"SwitchStmt"}},
    /* 37*/ {"Stmt", {"LoopStmt"}},
    /* 38*/ {"Stmt", {"TryStmt"}},
    /* 39*/ {"Stmt", {"ReturnStmt"}},
    /* 40*/ {"Stmt", {"PrintStmt"}},
    /* 41*/ {"Stmt", {"InputStmt"}},
    /* 42*/ {"Stmt", {"inc", "ID", ";;"}},
    /* 43*/ {"Stmt", {"dec", "ID", ";;"}},
    /* 44*/ {"Stmt", {"break", ";;"}},
    /* 45*/ {"Stmt", {"continue", ";;"}},
    /* 46*/ {"Stmt", {"Block"}},
    /* 47*/ {"VarDecl", {"Type", "ID", "VarTail", ";;"}},
    /* 48*/ {"VarDecl", {"make", "ID", "ID", ";;"}},
    /* 49*/ {"VarTail", {":=", "Expr"}},
    /* 50*/ {"VarTail", {"(", "Expr", ")"}},
    /* 51*/ {"VarTail", {}},   // ε
    /* 52*/ {"IdStmt", {"ID", "IdTail"}},
    /* 53*/ {"IdTail", {"(", "Args", ")", ";;"}},
    /* 54*/ {"IdTail", {"Access", "IdEnd", ";;"}},
    /* 55*/ {"Access", {"{", "Expr", "}", "Access"}},
    /* 56*/ {"Access", {".", "ID", "Access"}},
    /* 57*/ {"Access", {}},   // ε
    /* 58*/ {"IdEnd", {"AssignOp", "Expr"}},
    /* 59*/ {"IdEnd", {"inc"}},
    /* 60*/ {"IdEnd", {"dec"}},
    /* 61*/ {"AssignOp", {":="}},
    /* 62*/ {"AssignOp", {"+:="}},
    /* 63*/ {"AssignOp", {"-:="}},
    /* 64*/ {"AssignOp", {"*:="}},
    /* 65*/ {"AssignOp", {"/:="}},
    /* 66*/ {"AssignOp", {"%:="}},
    /* 67*/ {"PrintStmt", {"print", "(", "Args", ")", ";;"}},
    /* 68*/ {"InputStmt", {"input", "(", "ID", ")", ";;"}},
    /* 69*/ {"IfStmt", {"chk", "(", "Expr", ")", "Block", "ElsePart"}},
    /* 70*/ {"ElsePart", {"otherwise", "ElseBody"}},
    /* 71*/ {"ElsePart", {}},   // ε
    /* 72*/ {"ElseBody", {"Block"}},
    /* 73*/ {"ElseBody", {"IfStmt"}},
    /* 74*/ {"SwitchStmt", {"choose", "(", "Expr", ")", "[", "CaseList", "]"}},
    /* 75*/ {"CaseList", {"CaseClause", "CaseList"}},
    /* 76*/ {"CaseList", {}},   // ε
    /* 77*/ {"CaseClause", {"case", "Expr", ":", "StmtList"}},
    /* 78*/ {"CaseClause", {"default", ":", "StmtList"}},
    /* 79*/ {"LoopStmt", {"begin", "LoopKind"}},
    /* 80*/ {"LoopKind", {"for", "(", "ForInit", ";;", "ForCond", ";;", "ForStep", ")", "StmtList", "endfor"}},
    /* 81*/ {"LoopKind", {"while", "(", "Expr", ")", "StmtList", "endwhile"}},
    /* 82*/ {"ForInit", {"Type", "ID", ":=", "Expr"}},
    /* 83*/ {"ForInit", {"ID", ":=", "Expr"}},
    /* 84*/ {"ForInit", {}},   // ε
    /* 85*/ {"ForCond", {"Expr"}},
    /* 86*/ {"ForCond", {}},   // ε
    /* 87*/ {"ForStep", {"inc", "ID"}},
    /* 88*/ {"ForStep", {"dec", "ID"}},
    /* 89*/ {"ForStep", {"ID", "IdEnd"}},
    /* 90*/ {"ForStep", {}},   // ε
    /* 91*/ {"TryStmt", {"try", "Block", "catch", "Block"}},
    /* 92*/ {"ReturnStmt", {"return", "ReturnVal", ";;"}},
    /* 93*/ {"ReturnVal", {"Expr"}},
    /* 94*/ {"ReturnVal", {}},   // ε
    /* 95*/ {"Args", {"Expr", "ArgsTail"}},
    /* 96*/ {"Args", {}},   // ε
    /* 97*/ {"ArgsTail", {",", "Expr", "ArgsTail"}},
    /* 98*/ {"ArgsTail", {}},   // ε
    /* 99*/ {"Expr", {"OrExpr", "TernaryOpt"}},
    /*100*/ {"TernaryOpt", {"?", "Expr", ":", "Expr"}},
    /*101*/ {"TernaryOpt", {}},   // ε
    /*102*/ {"OrExpr", {"AndExpr", "OrRest"}},
    /*103*/ {"OrRest", {"or", "AndExpr", "OrRest"}},
    /*104*/ {"OrRest", {}},   // ε
    /*105*/ {"AndExpr", {"BitExpr", "AndRest"}},
    /*106*/ {"AndRest", {"and", "BitExpr", "AndRest"}},
    /*107*/ {"AndRest", {}},   // ε
    /*108*/ {"BitExpr", {"EqExpr", "BitRest"}},
    /*109*/ {"BitRest", {"BitOp", "EqExpr", "BitRest"}},
    /*110*/ {"BitRest", {}},   // ε
    /*111*/ {"BitOp", {"&"}},
    /*112*/ {"BitOp", {"^"}},
    /*113*/ {"BitOp", {"<<"}},
    /*114*/ {"BitOp", {">>"}},
    /*115*/ {"EqExpr", {"RelExpr", "EqRest"}},
    /*116*/ {"EqRest", {"chkEqual", "RelExpr", "EqRest"}},
    /*117*/ {"EqRest", {}},   // ε
    /*118*/ {"RelExpr", {"AddExpr", "RelRest"}},
    /*119*/ {"RelRest", {"RelOp", "AddExpr", "RelRest"}},
    /*120*/ {"RelRest", {}},   // ε
    /*121*/ {"RelOp", {"<"}},
    /*122*/ {"RelOp", {">"}},
    /*123*/ {"RelOp", {"<="}},
    /*124*/ {"RelOp", {">="}},
    /*125*/ {"AddExpr", {"MulExpr", "AddRest"}},
    /*126*/ {"AddRest", {"AddOp", "MulExpr", "AddRest"}},
    /*127*/ {"AddRest", {}},   // ε
    /*128*/ {"AddOp", {"+"}},
    /*129*/ {"AddOp", {"-"}},
    /*130*/ {"MulExpr", {"Unary", "MulRest"}},
    /*131*/ {"MulRest", {"MulOp", "Unary", "MulRest"}},
    /*132*/ {"MulRest", {}},   // ε
    /*133*/ {"MulOp", {"*"}},
    /*134*/ {"MulOp", {"/"}},
    /*135*/ {"MulOp", {"%"}},
    /*136*/ {"Unary", {"not", "Unary"}},
    /*137*/ {"Unary", {"-", "Unary"}},
    /*138*/ {"Unary", {"~", "Unary"}},
    /*139*/ {"Unary", {"Primary"}},
    /*140*/ {"Primary", {"NUMBER"}},
    /*141*/ {"Primary", {"DOTTEDNUMBER"}},
    /*142*/ {"Primary", {"WORD"}},
    /*143*/ {"Primary", {"CHAR"}},
    /*144*/ {"Primary", {"true"}},
    /*145*/ {"Primary", {"false"}},
    /*146*/ {"Primary", {"Null"}},
    /*147*/ {"Primary", {"ID", "PrimaryTail"}},
    /*148*/ {"Primary", {"(", "ParenBody"}},
    /*149*/ {"PrimaryTail", {"(", "Args", ")"}},
    /*150*/ {"PrimaryTail", {"Access"}},
    /*151*/ {"ParenBody", {")"}},
    /*152*/ {"ParenBody", {"Expr", "ArgsTail", ")"}},
};

// ---------------------------------------------------------------- NULLABLE (FIRST contains ε)
set<string> nullableSet = {"Program", "UseList", "ItemList", "FieldList", "Params", "ParamsTail", "TypeTail", "StmtList", "VarTail", "Access", "ElsePart", "CaseList", "ForInit", "ForCond", "ForStep", "ReturnVal", "Args", "ArgsTail", "TernaryOpt", "OrRest", "AndRest", "BitRest", "EqRest", "RelRest", "AddRest", "MulRest", "PrimaryTail"};

// ---------------------------------------------------------------- FIRST sets
map<string, set<string>> FIRST = {
    {"Program", {"USE", "align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"UseList", {"USE"}},
    {"UseDecl", {"USE"}},
    {"ItemList", {"align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"Item", {"align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"ItemTail", {"func", "mainClass"}},
    {"StructDecl", {"make"}},
    {"FieldList", {"align", "char", "dottednumber", "flag", "join", "non", "number", "pair", "vector", "word"}},
    {"Params", {"align", "char", "dottednumber", "flag", "join", "non", "number", "pair", "vector", "word"}},
    {"ParamsTail", {","}},
    {"Param", {"align", "char", "dottednumber", "flag", "join", "non", "number", "pair", "vector", "word"}},
    {"Type", {"align", "char", "dottednumber", "flag", "join", "non", "number", "pair", "vector", "word"}},
    {"TypeTail", {","}},
    {"Block", {"["}},
    {"StmtList", {"ID", "[", "align", "begin", "break", "char", "chk", "choose", "continue", "dec", "dottednumber", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"Stmt", {"ID", "[", "align", "begin", "break", "char", "chk", "choose", "continue", "dec", "dottednumber", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"VarDecl", {"align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"VarTail", {"(", ":="}},
    {"IdStmt", {"ID"}},
    {"IdTail", {"%:=", "(", "*:=", "+:=", "-:=", ".", "/:=", ":=", "dec", "inc", "{"}},
    {"Access", {".", "{"}},
    {"IdEnd", {"%:=", "*:=", "+:=", "-:=", "/:=", ":=", "dec", "inc"}},
    {"AssignOp", {"%:=", "*:=", "+:=", "-:=", "/:=", ":="}},
    {"PrintStmt", {"print"}},
    {"InputStmt", {"input"}},
    {"IfStmt", {"chk"}},
    {"ElsePart", {"otherwise"}},
    {"ElseBody", {"[", "chk"}},
    {"SwitchStmt", {"choose"}},
    {"CaseList", {"case", "default"}},
    {"CaseClause", {"case", "default"}},
    {"LoopStmt", {"begin"}},
    {"LoopKind", {"for", "while"}},
    {"ForInit", {"ID", "align", "char", "dottednumber", "flag", "join", "non", "number", "pair", "vector", "word"}},
    {"ForCond", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"ForStep", {"ID", "dec", "inc"}},
    {"TryStmt", {"try"}},
    {"ReturnStmt", {"return"}},
    {"ReturnVal", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"Args", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"ArgsTail", {","}},
    {"Expr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"TernaryOpt", {"?"}},
    {"OrExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"OrRest", {"or"}},
    {"AndExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"AndRest", {"and"}},
    {"BitExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"BitRest", {"&", "<<", ">>", "^"}},
    {"BitOp", {"&", "<<", ">>", "^"}},
    {"EqExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"EqRest", {"chkEqual"}},
    {"RelExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"RelRest", {"<", "<=", ">", ">="}},
    {"RelOp", {"<", "<=", ">", ">="}},
    {"AddExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"AddRest", {"+", "-"}},
    {"AddOp", {"+", "-"}},
    {"MulExpr", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"MulRest", {"%", "*", "/"}},
    {"MulOp", {"%", "*", "/"}},
    {"Unary", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"Primary", {"(", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "true"}},
    {"PrimaryTail", {"(", ".", "{"}},
    {"ParenBody", {"(", ")", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
};

// ---------------------------------------------------------------- FOLLOW sets
map<string, set<string>> FOLLOW = {
    {"Program", {"$"}},
    {"UseList", {"$", "align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"UseDecl", {"$", "USE", "align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"ItemList", {"$"}},
    {"Item", {"$", "align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"ItemTail", {"$", "align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"StructDecl", {"$", "align", "char", "dottednumber", "flag", "join", "make", "non", "number", "pair", "vector", "word"}},
    {"FieldList", {"]"}},
    {"Params", {")"}},
    {"ParamsTail", {")"}},
    {"Param", {")", ","}},
    {"Type", {",", ">", "ID", "func", "mainClass"}},
    {"TypeTail", {">"}},
    {"Block", {"$", "ID", "[", "]", "align", "begin", "break", "case", "catch", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "otherwise", "pair", "print", "return", "try", "vector", "word"}},
    {"StmtList", {"]", "case", "default", "endfor", "endwhile"}},
    {"Stmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"VarDecl", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"VarTail", {";;"}},
    {"IdStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"IdTail", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"Access", {"%", "%:=", "&", ")", "*", "*:=", "+", "+:=", ",", "-", "-:=", "/", "/:=", ":", ":=", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "dec", "inc", "or", "}"}},
    {"IdEnd", {")", ";;"}},
    {"AssignOp", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"PrintStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"InputStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"IfStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"ElsePart", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"ElseBody", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"SwitchStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"CaseList", {"]"}},
    {"CaseClause", {"]", "case", "default"}},
    {"LoopStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"LoopKind", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"ForInit", {";;"}},
    {"ForCond", {";;"}},
    {"ForStep", {")"}},
    {"TryStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"ReturnStmt", {"ID", "[", "]", "align", "begin", "break", "case", "char", "chk", "choose", "continue", "dec", "default", "dottednumber", "endfor", "endwhile", "flag", "inc", "input", "join", "make", "non", "number", "pair", "print", "return", "try", "vector", "word"}},
    {"ReturnVal", {";;"}},
    {"Args", {")"}},
    {"ArgsTail", {")"}},
    {"Expr", {")", ",", ":", ";;", "}"}},
    {"TernaryOpt", {")", ",", ":", ";;", "}"}},
    {"OrExpr", {")", ",", ":", ";;", "?", "}"}},
    {"OrRest", {")", ",", ":", ";;", "?", "}"}},
    {"AndExpr", {")", ",", ":", ";;", "?", "or", "}"}},
    {"AndRest", {")", ",", ":", ";;", "?", "or", "}"}},
    {"BitExpr", {")", ",", ":", ";;", "?", "and", "or", "}"}},
    {"BitRest", {")", ",", ":", ";;", "?", "and", "or", "}"}},
    {"BitOp", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"EqExpr", {"&", ")", ",", ":", ";;", "<<", ">>", "?", "^", "and", "or", "}"}},
    {"EqRest", {"&", ")", ",", ":", ";;", "<<", ">>", "?", "^", "and", "or", "}"}},
    {"RelExpr", {"&", ")", ",", ":", ";;", "<<", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"RelRest", {"&", ")", ",", ":", ";;", "<<", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"RelOp", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"AddExpr", {"&", ")", ",", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"AddRest", {"&", ")", ",", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"AddOp", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"MulExpr", {"&", ")", "+", ",", "-", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"MulRest", {"&", ")", "+", ",", "-", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"MulOp", {"(", "-", "CHAR", "DOTTEDNUMBER", "ID", "NUMBER", "Null", "WORD", "false", "not", "true", "~"}},
    {"Unary", {"%", "&", ")", "*", "+", ",", "-", "/", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"Primary", {"%", "&", ")", "*", "+", ",", "-", "/", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"PrimaryTail", {"%", "&", ")", "*", "+", ",", "-", "/", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
    {"ParenBody", {"%", "&", ")", "*", "+", ",", "-", "/", ":", ";;", "<", "<<", "<=", ">", ">=", ">>", "?", "^", "and", "chkEqual", "or", "}"}},
};

// ---------------------------------------------------------------- LL(1) PARSING TABLE
map<string, map<string, int>> M = {
    {"Program", {
        // 0: Program -> UseList ItemList
        {"$",0}, {"USE",0}, {"align",0}, {"char",0}, {"dottednumber",0}, {"flag",0}, {"join",0}, {"make",0},
        {"non",0}, {"number",0}, {"pair",0}, {"vector",0}, {"word",0},
    }},
    {"UseList", {
        // 2: UseList -> ε
        {"$",2}, {"align",2}, {"char",2}, {"dottednumber",2}, {"flag",2}, {"join",2}, {"make",2}, {"non",2},
        {"number",2}, {"pair",2}, {"vector",2}, {"word",2},
        // 1: UseList -> UseDecl UseList
        {"USE",1},
    }},
    {"UseDecl", {
        // 3: UseDecl -> USE HEADER
        {"USE",3},
    }},
    {"ItemList", {
        // 5: ItemList -> ε
        {"$",5},
        // 4: ItemList -> Item ItemList
        {"align",4}, {"char",4}, {"dottednumber",4}, {"flag",4}, {"join",4}, {"make",4}, {"non",4}, {"number",4},
        {"pair",4}, {"vector",4}, {"word",4},
    }},
    {"Item", {
        // 6: Item -> Type ItemTail
        {"align",6}, {"char",6}, {"dottednumber",6}, {"flag",6}, {"join",6}, {"non",6}, {"number",6}, {"pair",6},
        {"vector",6}, {"word",6},
        // 7: Item -> StructDecl
        {"make",7},
    }},
    {"ItemTail", {
        // 8: ItemTail -> func ID ( Params ) Block
        {"func",8},
        // 9: ItemTail -> mainClass ( ) Block
        {"mainClass",9},
    }},
    {"StructDecl", {
        // 10: StructDecl -> make ID [ FieldList ] ;;
        {"make",10},
    }},
    {"FieldList", {
        // 12: FieldList -> ε
        {"]",12},
        // 11: FieldList -> Type ID ;; FieldList
        {"align",11}, {"char",11}, {"dottednumber",11}, {"flag",11}, {"join",11}, {"non",11}, {"number",11},
        {"pair",11}, {"vector",11}, {"word",11},
    }},
    {"Params", {
        // 14: Params -> ε
        {")",14},
        // 13: Params -> Param ParamsTail
        {"align",13}, {"char",13}, {"dottednumber",13}, {"flag",13}, {"join",13}, {"non",13}, {"number",13},
        {"pair",13}, {"vector",13}, {"word",13},
    }},
    {"ParamsTail", {
        // 16: ParamsTail -> ε
        {")",16},
        // 15: ParamsTail -> , Param ParamsTail
        {",",15},
    }},
    {"Param", {
        // 17: Param -> Type ID
        {"align",17}, {"char",17}, {"dottednumber",17}, {"flag",17}, {"join",17}, {"non",17}, {"number",17},
        {"pair",17}, {"vector",17}, {"word",17},
    }},
    {"Type", {
        // 25: Type -> align < Type >
        {"align",25},
        // 20: Type -> char
        {"char",20},
        // 19: Type -> dottednumber
        {"dottednumber",19},
        // 21: Type -> flag
        {"flag",21},
        // 27: Type -> join < Type TypeTail >
        {"join",27},
        // 23: Type -> non
        {"non",23},
        // 18: Type -> number
        {"number",18},
        // 26: Type -> pair < Type , Type >
        {"pair",26},
        // 24: Type -> vector < Type >
        {"vector",24},
        // 22: Type -> word
        {"word",22},
    }},
    {"TypeTail", {
        // 28: TypeTail -> , Type TypeTail
        {",",28},
        // 29: TypeTail -> ε
        {">",29},
    }},
    {"Block", {
        // 30: Block -> [ StmtList ]
        {"[",30},
    }},
    {"StmtList", {
        // 31: StmtList -> Stmt StmtList
        {"ID",31}, {"[",31}, {"align",31}, {"begin",31}, {"break",31}, {"char",31}, {"chk",31}, {"choose",31},
        {"continue",31}, {"dec",31}, {"dottednumber",31}, {"flag",31}, {"inc",31}, {"input",31}, {"join",31},
        {"make",31}, {"non",31}, {"number",31}, {"pair",31}, {"print",31}, {"return",31}, {"try",31}, {"vector",31},
        {"word",31},
        // 32: StmtList -> ε
        {"]",32}, {"case",32}, {"default",32}, {"endfor",32}, {"endwhile",32},
    }},
    {"Stmt", {
        // 34: Stmt -> IdStmt
        {"ID",34},
        // 46: Stmt -> Block
        {"[",46},
        // 33: Stmt -> VarDecl
        {"align",33}, {"char",33}, {"dottednumber",33}, {"flag",33}, {"join",33}, {"make",33}, {"non",33},
        {"number",33}, {"pair",33}, {"vector",33}, {"word",33},
        // 37: Stmt -> LoopStmt
        {"begin",37},
        // 44: Stmt -> break ;;
        {"break",44},
        // 35: Stmt -> IfStmt
        {"chk",35},
        // 36: Stmt -> SwitchStmt
        {"choose",36},
        // 45: Stmt -> continue ;;
        {"continue",45},
        // 43: Stmt -> dec ID ;;
        {"dec",43},
        // 42: Stmt -> inc ID ;;
        {"inc",42},
        // 41: Stmt -> InputStmt
        {"input",41},
        // 40: Stmt -> PrintStmt
        {"print",40},
        // 39: Stmt -> ReturnStmt
        {"return",39},
        // 38: Stmt -> TryStmt
        {"try",38},
    }},
    {"VarDecl", {
        // 47: VarDecl -> Type ID VarTail ;;
        {"align",47}, {"char",47}, {"dottednumber",47}, {"flag",47}, {"join",47}, {"non",47}, {"number",47},
        {"pair",47}, {"vector",47}, {"word",47},
        // 48: VarDecl -> make ID ID ;;
        {"make",48},
    }},
    {"VarTail", {
        // 50: VarTail -> ( Expr )
        {"(",50},
        // 49: VarTail -> := Expr
        {":=",49},
        // 51: VarTail -> ε
        {";;",51},
    }},
    {"IdStmt", {
        // 52: IdStmt -> ID IdTail
        {"ID",52},
    }},
    {"IdTail", {
        // 54: IdTail -> Access IdEnd ;;
        {"%:=",54}, {"*:=",54}, {"+:=",54}, {"-:=",54}, {".",54}, {"/:=",54}, {":=",54}, {"dec",54}, {"inc",54},
        {"{",54},
        // 53: IdTail -> ( Args ) ;;
        {"(",53},
    }},
    {"Access", {
        // 57: Access -> ε
        {"%",57}, {"%:=",57}, {"&",57}, {")",57}, {"*",57}, {"*:=",57}, {"+",57}, {"+:=",57}, {",",57}, {"-",57},
        {"-:=",57}, {"/",57}, {"/:=",57}, {":",57}, {":=",57}, {";;",57}, {"<",57}, {"<<",57}, {"<=",57}, {">",57},
        {">=",57}, {">>",57}, {"?",57}, {"^",57}, {"and",57}, {"chkEqual",57}, {"dec",57}, {"inc",57}, {"or",57},
        {"}",57},
        // 56: Access -> . ID Access
        {".",56},
        // 55: Access -> { Expr } Access
        {"{",55},
    }},
    {"IdEnd", {
        // 58: IdEnd -> AssignOp Expr
        {"%:=",58}, {"*:=",58}, {"+:=",58}, {"-:=",58}, {"/:=",58}, {":=",58},
        // 60: IdEnd -> dec
        {"dec",60},
        // 59: IdEnd -> inc
        {"inc",59},
    }},
    {"AssignOp", {
        // 66: AssignOp -> %:=
        {"%:=",66},
        // 64: AssignOp -> *:=
        {"*:=",64},
        // 62: AssignOp -> +:=
        {"+:=",62},
        // 63: AssignOp -> -:=
        {"-:=",63},
        // 65: AssignOp -> /:=
        {"/:=",65},
        // 61: AssignOp -> :=
        {":=",61},
    }},
    {"PrintStmt", {
        // 67: PrintStmt -> print ( Args ) ;;
        {"print",67},
    }},
    {"InputStmt", {
        // 68: InputStmt -> input ( ID ) ;;
        {"input",68},
    }},
    {"IfStmt", {
        // 69: IfStmt -> chk ( Expr ) Block ElsePart
        {"chk",69},
    }},
    {"ElsePart", {
        // 71: ElsePart -> ε
        {"ID",71}, {"[",71}, {"]",71}, {"align",71}, {"begin",71}, {"break",71}, {"case",71}, {"char",71},
        {"chk",71}, {"choose",71}, {"continue",71}, {"dec",71}, {"default",71}, {"dottednumber",71}, {"endfor",71},
        {"endwhile",71}, {"flag",71}, {"inc",71}, {"input",71}, {"join",71}, {"make",71}, {"non",71}, {"number",71},
        {"pair",71}, {"print",71}, {"return",71}, {"try",71}, {"vector",71}, {"word",71},
        // 70: ElsePart -> otherwise ElseBody
        {"otherwise",70},
    }},
    {"ElseBody", {
        // 72: ElseBody -> Block
        {"[",72},
        // 73: ElseBody -> IfStmt
        {"chk",73},
    }},
    {"SwitchStmt", {
        // 74: SwitchStmt -> choose ( Expr ) [ CaseList ]
        {"choose",74},
    }},
    {"CaseList", {
        // 76: CaseList -> ε
        {"]",76},
        // 75: CaseList -> CaseClause CaseList
        {"case",75}, {"default",75},
    }},
    {"CaseClause", {
        // 77: CaseClause -> case Expr : StmtList
        {"case",77},
        // 78: CaseClause -> default : StmtList
        {"default",78},
    }},
    {"LoopStmt", {
        // 79: LoopStmt -> begin LoopKind
        {"begin",79},
    }},
    {"LoopKind", {
        // 80: LoopKind -> for ( ForInit ;; ForCond ;; ForStep ) StmtList endfor
        {"for",80},
        // 81: LoopKind -> while ( Expr ) StmtList endwhile
        {"while",81},
    }},
    {"ForInit", {
        // 84: ForInit -> ε
        {";;",84},
        // 83: ForInit -> ID := Expr
        {"ID",83},
        // 82: ForInit -> Type ID := Expr
        {"align",82}, {"char",82}, {"dottednumber",82}, {"flag",82}, {"join",82}, {"non",82}, {"number",82},
        {"pair",82}, {"vector",82}, {"word",82},
    }},
    {"ForCond", {
        // 85: ForCond -> Expr
        {"(",85}, {"-",85}, {"CHAR",85}, {"DOTTEDNUMBER",85}, {"ID",85}, {"NUMBER",85}, {"Null",85}, {"WORD",85},
        {"false",85}, {"not",85}, {"true",85}, {"~",85},
        // 86: ForCond -> ε
        {";;",86},
    }},
    {"ForStep", {
        // 90: ForStep -> ε
        {")",90},
        // 89: ForStep -> ID IdEnd
        {"ID",89},
        // 88: ForStep -> dec ID
        {"dec",88},
        // 87: ForStep -> inc ID
        {"inc",87},
    }},
    {"TryStmt", {
        // 91: TryStmt -> try Block catch Block
        {"try",91},
    }},
    {"ReturnStmt", {
        // 92: ReturnStmt -> return ReturnVal ;;
        {"return",92},
    }},
    {"ReturnVal", {
        // 93: ReturnVal -> Expr
        {"(",93}, {"-",93}, {"CHAR",93}, {"DOTTEDNUMBER",93}, {"ID",93}, {"NUMBER",93}, {"Null",93}, {"WORD",93},
        {"false",93}, {"not",93}, {"true",93}, {"~",93},
        // 94: ReturnVal -> ε
        {";;",94},
    }},
    {"Args", {
        // 95: Args -> Expr ArgsTail
        {"(",95}, {"-",95}, {"CHAR",95}, {"DOTTEDNUMBER",95}, {"ID",95}, {"NUMBER",95}, {"Null",95}, {"WORD",95},
        {"false",95}, {"not",95}, {"true",95}, {"~",95},
        // 96: Args -> ε
        {")",96},
    }},
    {"ArgsTail", {
        // 98: ArgsTail -> ε
        {")",98},
        // 97: ArgsTail -> , Expr ArgsTail
        {",",97},
    }},
    {"Expr", {
        // 99: Expr -> OrExpr TernaryOpt
        {"(",99}, {"-",99}, {"CHAR",99}, {"DOTTEDNUMBER",99}, {"ID",99}, {"NUMBER",99}, {"Null",99}, {"WORD",99},
        {"false",99}, {"not",99}, {"true",99}, {"~",99},
    }},
    {"TernaryOpt", {
        // 101: TernaryOpt -> ε
        {")",101}, {",",101}, {":",101}, {";;",101}, {"}",101},
        // 100: TernaryOpt -> ? Expr : Expr
        {"?",100},
    }},
    {"OrExpr", {
        // 102: OrExpr -> AndExpr OrRest
        {"(",102}, {"-",102}, {"CHAR",102}, {"DOTTEDNUMBER",102}, {"ID",102}, {"NUMBER",102}, {"Null",102},
        {"WORD",102}, {"false",102}, {"not",102}, {"true",102}, {"~",102},
    }},
    {"OrRest", {
        // 104: OrRest -> ε
        {")",104}, {",",104}, {":",104}, {";;",104}, {"?",104}, {"}",104},
        // 103: OrRest -> or AndExpr OrRest
        {"or",103},
    }},
    {"AndExpr", {
        // 105: AndExpr -> BitExpr AndRest
        {"(",105}, {"-",105}, {"CHAR",105}, {"DOTTEDNUMBER",105}, {"ID",105}, {"NUMBER",105}, {"Null",105},
        {"WORD",105}, {"false",105}, {"not",105}, {"true",105}, {"~",105},
    }},
    {"AndRest", {
        // 107: AndRest -> ε
        {")",107}, {",",107}, {":",107}, {";;",107}, {"?",107}, {"or",107}, {"}",107},
        // 106: AndRest -> and BitExpr AndRest
        {"and",106},
    }},
    {"BitExpr", {
        // 108: BitExpr -> EqExpr BitRest
        {"(",108}, {"-",108}, {"CHAR",108}, {"DOTTEDNUMBER",108}, {"ID",108}, {"NUMBER",108}, {"Null",108},
        {"WORD",108}, {"false",108}, {"not",108}, {"true",108}, {"~",108},
    }},
    {"BitRest", {
        // 109: BitRest -> BitOp EqExpr BitRest
        {"&",109}, {"<<",109}, {">>",109}, {"^",109},
        // 110: BitRest -> ε
        {")",110}, {",",110}, {":",110}, {";;",110}, {"?",110}, {"and",110}, {"or",110}, {"}",110},
    }},
    {"BitOp", {
        // 111: BitOp -> &
        {"&",111},
        // 113: BitOp -> <<
        {"<<",113},
        // 114: BitOp -> >>
        {">>",114},
        // 112: BitOp -> ^
        {"^",112},
    }},
    {"EqExpr", {
        // 115: EqExpr -> RelExpr EqRest
        {"(",115}, {"-",115}, {"CHAR",115}, {"DOTTEDNUMBER",115}, {"ID",115}, {"NUMBER",115}, {"Null",115},
        {"WORD",115}, {"false",115}, {"not",115}, {"true",115}, {"~",115},
    }},
    {"EqRest", {
        // 117: EqRest -> ε
        {"&",117}, {")",117}, {",",117}, {":",117}, {";;",117}, {"<<",117}, {">>",117}, {"?",117}, {"^",117},
        {"and",117}, {"or",117}, {"}",117},
        // 116: EqRest -> chkEqual RelExpr EqRest
        {"chkEqual",116},
    }},
    {"RelExpr", {
        // 118: RelExpr -> AddExpr RelRest
        {"(",118}, {"-",118}, {"CHAR",118}, {"DOTTEDNUMBER",118}, {"ID",118}, {"NUMBER",118}, {"Null",118},
        {"WORD",118}, {"false",118}, {"not",118}, {"true",118}, {"~",118},
    }},
    {"RelRest", {
        // 120: RelRest -> ε
        {"&",120}, {")",120}, {",",120}, {":",120}, {";;",120}, {"<<",120}, {">>",120}, {"?",120}, {"^",120},
        {"and",120}, {"chkEqual",120}, {"or",120}, {"}",120},
        // 119: RelRest -> RelOp AddExpr RelRest
        {"<",119}, {"<=",119}, {">",119}, {">=",119},
    }},
    {"RelOp", {
        // 121: RelOp -> <
        {"<",121},
        // 123: RelOp -> <=
        {"<=",123},
        // 122: RelOp -> >
        {">",122},
        // 124: RelOp -> >=
        {">=",124},
    }},
    {"AddExpr", {
        // 125: AddExpr -> MulExpr AddRest
        {"(",125}, {"-",125}, {"CHAR",125}, {"DOTTEDNUMBER",125}, {"ID",125}, {"NUMBER",125}, {"Null",125},
        {"WORD",125}, {"false",125}, {"not",125}, {"true",125}, {"~",125},
    }},
    {"AddRest", {
        // 127: AddRest -> ε
        {"&",127}, {")",127}, {",",127}, {":",127}, {";;",127}, {"<",127}, {"<<",127}, {"<=",127}, {">",127},
        {">=",127}, {">>",127}, {"?",127}, {"^",127}, {"and",127}, {"chkEqual",127}, {"or",127}, {"}",127},
        // 126: AddRest -> AddOp MulExpr AddRest
        {"+",126}, {"-",126},
    }},
    {"AddOp", {
        // 128: AddOp -> +
        {"+",128},
        // 129: AddOp -> -
        {"-",129},
    }},
    {"MulExpr", {
        // 130: MulExpr -> Unary MulRest
        {"(",130}, {"-",130}, {"CHAR",130}, {"DOTTEDNUMBER",130}, {"ID",130}, {"NUMBER",130}, {"Null",130},
        {"WORD",130}, {"false",130}, {"not",130}, {"true",130}, {"~",130},
    }},
    {"MulRest", {
        // 131: MulRest -> MulOp Unary MulRest
        {"%",131}, {"*",131}, {"/",131},
        // 132: MulRest -> ε
        {"&",132}, {")",132}, {"+",132}, {",",132}, {"-",132}, {":",132}, {";;",132}, {"<",132}, {"<<",132},
        {"<=",132}, {">",132}, {">=",132}, {">>",132}, {"?",132}, {"^",132}, {"and",132}, {"chkEqual",132},
        {"or",132}, {"}",132},
    }},
    {"MulOp", {
        // 135: MulOp -> %
        {"%",135},
        // 133: MulOp -> *
        {"*",133},
        // 134: MulOp -> /
        {"/",134},
    }},
    {"Unary", {
        // 139: Unary -> Primary
        {"(",139}, {"CHAR",139}, {"DOTTEDNUMBER",139}, {"ID",139}, {"NUMBER",139}, {"Null",139}, {"WORD",139},
        {"false",139}, {"true",139},
        // 137: Unary -> - Unary
        {"-",137},
        // 136: Unary -> not Unary
        {"not",136},
        // 138: Unary -> ~ Unary
        {"~",138},
    }},
    {"Primary", {
        // 148: Primary -> ( ParenBody
        {"(",148},
        // 143: Primary -> CHAR
        {"CHAR",143},
        // 141: Primary -> DOTTEDNUMBER
        {"DOTTEDNUMBER",141},
        // 147: Primary -> ID PrimaryTail
        {"ID",147},
        // 140: Primary -> NUMBER
        {"NUMBER",140},
        // 146: Primary -> Null
        {"Null",146},
        // 142: Primary -> WORD
        {"WORD",142},
        // 145: Primary -> false
        {"false",145},
        // 144: Primary -> true
        {"true",144},
    }},
    {"PrimaryTail", {
        // 150: PrimaryTail -> Access
        {"%",150}, {"&",150}, {")",150}, {"*",150}, {"+",150}, {",",150}, {"-",150}, {".",150}, {"/",150}, {":",150},
        {";;",150}, {"<",150}, {"<<",150}, {"<=",150}, {">",150}, {">=",150}, {">>",150}, {"?",150}, {"^",150},
        {"and",150}, {"chkEqual",150}, {"or",150}, {"{",150}, {"}",150},
        // 149: PrimaryTail -> ( Args )
        {"(",149},
    }},
    {"ParenBody", {
        // 152: ParenBody -> Expr ArgsTail )
        {"(",152}, {"-",152}, {"CHAR",152}, {"DOTTEDNUMBER",152}, {"ID",152}, {"NUMBER",152}, {"Null",152},
        {"WORD",152}, {"false",152}, {"not",152}, {"true",152}, {"~",152},
        // 151: ParenBody -> )
        {")",151},
    }},
};

// ---------------------------------------------------------------- small helpers (no table building here)
set<string> NT, TERM;                                      // non-terminals / terminals
vector<string> ntOrder;                                    // non-terminals in order of appearance
map<string, int> epsProd;                                  // production of A that derives eps (A -> eps, or A -> B C with B, C nullable)
string START = "Program";

bool isNT(const string& s) { return NT.count(s) > 0; }

string prodText(int i) {
    string s = prods[i].lhs + " ->";
    if (prods[i].rhs.empty()) return s + " ε";
    for (const string& x : prods[i].rhs) s += " " + x;
    return s;
}

// Only bookkeeping: lists the non-terminals/terminals that occur in PRODS.
void initGrammar() {
    for (size_t k = 0; k < prods.size(); k++) {
        if (!NT.count(prods[k].lhs)) { NT.insert(prods[k].lhs); ntOrder.push_back(prods[k].lhs); }
        bool derivesEps = true;                            // every symbol on the right side is nullable (or the side is empty)
        for (const string& x : prods[k].rhs) if (!nullableSet.count(x)) derivesEps = false;
        if (derivesEps) epsProd[prods[k].lhs] = (int)k;
    }
    for (const Prod& p : prods) for (const string& x : p.rhs) if (!NT.count(x)) TERM.insert(x);
    TERM.insert("$");
}

// ================================================================ PARSER STATE
vector<Token>  toks;
vector<string> sym;                   // grammar symbol of every token
size_t pos = 0;
bool showTree = false, showTrace = false;

struct SyntaxError { int line, col; string msg; };
vector<SyntaxError> syntaxErrors;
vector<pair<int,int>> lexPositions;
bool suppress = false;               // after an error, stay quiet until one token has been matched (avoids cascades)

string symbolOf(const Token& t) {
    switch (t.type) {
        case TokenType::END_OF_FILE:  return "$";
        case TokenType::IDENTIFIER:   return "ID";
        case TokenType::NUMBER:       return "NUMBER";
        case TokenType::DOTTEDNUMBER: return "DOTTEDNUMBER";
        case TokenType::WORD:         return "WORD";
        case TokenType::CHAR:         return "CHAR";
        case TokenType::HEADER:       return "HEADER";
        case TokenType::INVALID:      return "NUMBER";   // already reported by the lexer
        default:                      return t.lexeme;
    }
}

string found() {
    const Token& t = toks[pos];
    return t.type == TokenType::END_OF_FILE ? "end of file" : "'" + t.lexeme + "'";
}

// How a terminal is described in a message.
string describe(const string& x) {
    if (x == "ID") return "a name";
    if (x == "HEADER") return "a library name like <iostream>";
    if (x == "NUMBER") return "a number";
    if (x == "DOTTEDNUMBER") return "a decimal number";
    if (x == "WORD") return "a string";
    if (x == "CHAR") return "a character";
    if (x == "$") return "end of file";
    return "'" + x + "'";
}

// What is expected when non-terminal A cannot start with the lookahead.
string expectedFor(const string& A) {
    static const map<string, string> friendly = {
        {"Expr","an expression"},{"OrExpr","an expression"},{"AndExpr","an expression"},{"BitExpr","an expression"},
        {"EqExpr","an expression"},{"RelExpr","an expression"},{"AddExpr","an expression"},{"MulExpr","an expression"},
        {"Unary","an expression"},{"Primary","an expression"},{"ParenBody","an expression or ')'"},
        {"Type","a type"},{"Stmt","a statement"},{"Block","'['"},{"ItemTail","'func' or 'mainClass'"},
        {"IdEnd","':=', '+:=', 'inc' or 'dec'"},{"IdTail","'(', ':=', '+:=', 'inc' or 'dec'"},
        {"LoopKind","'for' or 'while'"},{"ElseBody","'[' or 'chk'"},{"AssignOp","an assignment operator"},
    };
    auto f = friendly.find(A);
    if (f != friendly.end()) return f->second;
    string s; int n = 0;
    for (const auto& kv : M[A]) {
        if (n == 6) { s += ", ..."; break; }
        s += (n++ ? ", " : "") + describe(kv.first);
    }
    return s.empty() ? "something else" : s;
}

bool lexicalErrorAt(int line, int col) {
    for (const auto& p : lexPositions) if (p.first == line && p.second == col) return true;
    return false;
}

void report(int line, int col, const string& msg) {
    bool quiet = suppress;
    suppress = true;                                         // quiet until the next successful match
    if (quiet || lexicalErrorAt(line, col)) return;
    if (!syntaxErrors.empty() && syntaxErrors.back().line == line && syntaxErrors.back().col == col) return;
    syntaxErrors.push_back({line, col, msg});
}

// ================================================================ THE LL(1) DRIVER
struct StackItem { string s; int depth; };

string stackText(const vector<StackItem>& st) {
    string r;
    for (int i = (int)st.size() - 1; i >= 0; i--) {
        if (r.size() + st[i].s.size() + 1 > 38) { r += "..."; break; }
        r += st[i].s + " ";
    }
    return r;
}
string inputText() {
    string r;
    for (size_t i = pos, n = 0; i < sym.size() && n < 8; i++, n++) r += sym[i] + " ";
    return r;
}
int stepNo = 0;
void trace(const vector<StackItem>& st, const string& action) {
    if (!showTrace) return;
    printf("%4d | %-42s | %-34s | %s\n", ++stepNo, stackText(st).c_str(), inputText().c_str(), action.c_str());
}
void treeLine(int depth, const string& text) { if (showTree) cout << string(depth * 2, ' ') << text << "\n"; }

bool parseProgram(const vector<Token>& tokens) {
    toks = tokens; pos = 0; stepNo = 0; suppress = false;
    sym.clear(); syntaxErrors.clear();
    for (const Token& t : toks) sym.push_back(symbolOf(t));

    vector<StackItem> st;
    st.push_back({"$", 0});
    st.push_back({START, 0});
    if (showTrace) {
        printf("\n%4s | %-42s | %-34s | %s\n", "STEP", "STACK (top first)", "INPUT", "ACTION");
        printf("-----+--------------------------------------------+------------------------------------+----------------\n");
    }

    while (true) {
        StackItem top = st.back();
        string a = sym[pos];

        // ---------- bottom of the stack
        if (top.s == "$") {
            if (a == "$") { trace(st, "ACCEPT"); break; }
            report(toks[pos].line, toks[pos].col, "expected a function, struct or end of file but found " + found());
            trace(st, "error: leftover input, skip to the next function/struct");
            while (sym[pos] != "$" && !FIRST["ItemList"].count(sym[pos])) pos++;
            if (sym[pos] != "$") st.push_back({"ItemList", 0});
            continue;
        }

        // ---------- terminal on top of the stack
        if (!isNT(top.s)) {
            if (top.s == a) {
                trace(st, "match " + a);
                treeLine(top.depth, (a == "ID" || a == "NUMBER" || a == "DOTTEDNUMBER" || a == "WORD" || a == "CHAR" || a == "HEADER")
                                        ? a + " " + toks[pos].lexeme : a);
                st.pop_back(); pos++; suppress = false;
            } else if (top.s == ">" && a == ">>") {          // vector<vector<number>>: use one half of '>>'
                trace(st, "match > (half of >>)");
                treeLine(top.depth, ">");
                sym[pos] = ">"; st.pop_back(); suppress = false;
            } else {
                if (top.s == ";;" && pos > 0) {                // a missing ;; is reported right after the previous token
                    const Token& p = toks[pos - 1];
                    report(p.line, p.col + (int)p.lexeme.size(), "expected ';;' but found " + found());
                } else report(toks[pos].line, toks[pos].col, "expected " + describe(top.s) + " but found " + found());
                trace(st, "error: expected " + top.s + ", pop it");
                st.pop_back();
            }
            continue;
        }

        // ---------- non-terminal on top of the stack: look into the table
        // inside  vector<vector<number>>  the token '>>' closes two types, so TypeTail sees it as '>'
        string la = (top.s == "TypeTail" && a == ">>") ? ">" : a;
        int k = -1;
        auto cell = M[top.s].find(la);
        if (cell != M[top.s].end()) k = cell->second;
        else if (epsProd.count(top.s)) k = epsProd[top.s];     // empty cell of a nullable rule: use A -> eps and let the
                                                               // next symbol report the problem (same language, better message)
        if (k >= 0) {
            trace(st, prodText(k));
            treeLine(top.depth, top.s + (prods[k].rhs.empty() ? "  -> ε" : ""));
            st.pop_back();
            for (int i = (int)prods[k].rhs.size() - 1; i >= 0; i--) st.push_back({prods[k].rhs[i], top.depth + 1});
            continue;
        }

        // ---------- empty cell = syntax error (panic mode, "sync/pop")
        report(toks[pos].line, toks[pos].col, "expected " + expectedFor(top.s) + " but found " + found());
        if (a == "$" || FOLLOW[top.s].count(a)) {              // sync: the lookahead can follow A, so give up on A
            trace(st, "error: sync, pop " + top.s);
            st.pop_back();
        } else {                                               // skip the lookahead
            trace(st, "error: skip '" + toks[pos].lexeme + "'");
            pos++;
        }
    }

    if (!syntaxErrors.empty()) {
        for (const SyntaxError& e : syntaxErrors)
            cout << "\nSyntax error at line " << e.line << ", column " << e.col << ": " << e.msg << "\n";
        cout << "\n" << syntaxErrors.size() << " syntax error" << (syntaxErrors.size() == 1 ? "" : "s") << " found.\n";
        return false;
    }
    cout << "\nSyntax OK: the program follows the Axiom grammar.\n";
    return true;
}

// ================================================================ PRINTING THE SETS AND THE TABLE
string joinSet(const set<string>& s) {
    string r;
    for (const string& x : s) r += (r.empty() ? "" : " ") + (x == "," ? string("\",\"") : x);
    return r;
}

void printSets() {
    cout << "\nNULLABLE: ";
    for (const string& n : ntOrder) if (nullableSet.count(n)) cout << n << " ";
    cout << "\n\nFIRST sets\n";
    for (const string& n : ntOrder) cout << "  FIRST(" << n << ") = { " << joinSet(FIRST[n]) << (nullableSet.count(n) ? " ε" : "") << " }\n";
    cout << "\nFOLLOW sets\n";
    for (const string& n : ntOrder) cout << "  FOLLOW(" << n << ") = { " << joinSet(FOLLOW[n]) << " }\n";
}

void printTable() {
    cout << "\nLL(1) PARSING TABLE  (row = non-terminal, production -> terminals that select it)\n"
         << "An empty cell is an error; its \"sync\" set is FOLLOW(row).\n";
    for (const string& n : ntOrder) {
        map<int, set<string>> byProd;
        for (const auto& kv : M[n]) byProd[kv.second].insert(kv.first);
        cout << "\n" << n << "\n";
        for (const auto& kv : byProd) cout << "   " << prodText(kv.first) << "\n        on: " << joinSet(kv.second) << "\n";
    }
}

void printSummary() {
    int cells = 0;
    for (const auto& r : M) cells += (int)r.second.size();
    cout << "Grammar: " << prods.size() << " productions, " << NT.size() << " non-terminals, " << TERM.size() << " terminals.\n"
         << "Table:   " << cells << " filled cells (hard-coded from Axiom_First_Follow_Table.pdf, no conflicts: LL(1)).\n";
}

// ================================================================ driver
void analyze(const string& source) {
    Lexer lexer(source);
    vector<Token> tokens = lexer.tokenize(false);          // false = drop comments
    bool lexErrors = !lexer.errors().empty();
    lexPositions.clear();
    for (const LexError& e : lexer.errors()) lexPositions.push_back({e.line, e.col});
    if (lexErrors) {
        cout << "\nLexical errors (" << lexer.errors().size() << "):\n";
        for (const LexError& e : lexer.errors()) cout << "  line " << e.line << ", column " << e.col << ": " << e.message << "\n";
    }
    if (showTree) cout << "\nParse tree:\n\n";
    bool ok = parseProgram(tokens);
    if (lexErrors || !ok) cout << "\nErrors found in program.\n";
}

const char* DEMO_OK =
    "USE <iostream>\n"
    "\n"
    "number func fact(number n) [\n"
    "    chk (n <= 1) [ return 1;; ]\n"
    "    return n * fact(n - 1);;\n"
    "]\n"
    "\n"
    "non mainClass() [\n"
    "    number sum := 0;;\n"
    "    begin for (number i := 0 ;; i < 5 ;; inc i)\n"
    "        sum +:= i;;\n"
    "    endfor\n"
    "    chk (sum > 5 and not (sum chkEqual 0)) [\n"
    "        print(\"Big\");;\n"
    "    ] otherwise [\n"
    "        print(\"Small\");;\n"
    "    ]\n"
    "]\n";

const char* DEMO_ERR =
    "non mainClass() [\n"
    "    number x := 5\n"
    "    print(x);;\n"
    "    number y := ;;\n"
    "    chk (x > 1 [\n"
    "        print(x);;\n"
    "    ]\n"
    "    y := 3 +;;\n"
    "]\n";

string readFile(const string& path, bool& ok) {
    ifstream in(path, ios::binary);
    ok = (bool)in;
    stringstream ss;
    if (ok) ss << in.rdbuf();
    return ss.str();
}

#ifndef AXIOM_NO_MAIN
int main(int argc, char** argv) {
    initGrammar();

    if (argc >= 2) {                                        // command line:  ll1 file.axm [--tree] [--trace]
        string path;
        for (int i = 1; i < argc; i++) {
            string a = argv[i];
            if (a == "--tree") showTree = true;
            else if (a == "--trace") showTrace = true;
            else path = a;
        }
        bool ok;
        string src = readFile(path, ok);
        if (!ok) { cerr << "cannot open " << path << "\n"; return 2; }
        analyze(src);
        return 0;
    }

    string choice;
    while (true) {
        cout << "\n=========== AXIOM LL(1) TABLE-DRIVEN PARSER ===========\n"
             << "  1) Type / paste Axiom code and parse it\n"
             << "  2) Parse a file (e.g. valid.axm)\n"
             << "  3) Demo: valid program\n"
             << "  4) Demo: program with syntax errors\n"
             << "  5) Show parse tree:        " << (showTree ? "ON " : "OFF") << "  (press 5 to toggle)\n"
             << "  6) Show parsing trace:     " << (showTrace ? "ON " : "OFF") << "  (stack / input / action, press 6 to toggle)\n"
             << "  7) Print NULLABLE, FIRST and FOLLOW sets\n"
             << "  8) Print the LL(1) parsing table\n"
             << "  9) Grammar / table summary\n"
             << "  0) Exit\nChoose: ";
        if (!getline(cin, choice)) break;
        if (choice == "0") break;
        else if (choice == "1") {
            cout << "Enter Axiom code. Finish with a line containing only END\n";
            string line, src;
            while (getline(cin, line)) { if (line == "END" || line == "END\r") break; src += line + "\n"; }
            analyze(src);
        } else if (choice == "2") {
            cout << "File name: ";
            string path; getline(cin, path);
            bool ok; string src = readFile(path, ok);
            if (!ok) cout << "Cannot open '" << path << "'\n"; else analyze(src);
        } else if (choice == "3") { cout << "\n--- source ---\n" << DEMO_OK << "\n"; analyze(DEMO_OK); }
        else if (choice == "4")   { cout << "\n--- source ---\n" << DEMO_ERR << "\n"; analyze(DEMO_ERR); }
        else if (choice == "5")   showTree = !showTree;
        else if (choice == "6")   showTrace = !showTrace;
        else if (choice == "7")   printSets();
        else if (choice == "8")   printTable();
        else if (choice == "9")   printSummary();
        else if (!choice.empty()) cout << "Please choose 0-9.\n";
    }
    cout << "Bye.\n";
    return 0;
}
#endif
