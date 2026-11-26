// Axiom - TABLE-DRIVEN LL(1) PARSER (non-recursive, explicit stack)
//
//   build:   g++ -std=c++17 ll1parser.cpp -o ll1
//   run:     ./ll1 valid.axm            (add  --tree  and/or  --trace)
//            ./ll1                      (interactive menu)
//
// Pipeline:   Lexer (lexer.cpp)  ->  LL(1) table-driven parser (this file)
//
// How it works (the classic textbook algorithm):
//   1. The grammar is written below as plain BNF text (same as Axiom_Grammar.pdf).
//   2. At start-up the program computes  nullable, FIRST and FOLLOW  sets from it
//      and builds the parsing table  M[NonTerminal][Terminal] = production.
//      A cell that gets two productions is a conflict -> the grammar would not be LL(1).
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

// ================================================================ THE GRAMMAR (BNF)
// One production per alternative. "eps" is the empty string. Every symbol is separated by a space.
// Names that appear on a left-hand side are non-terminals; everything else is a terminal.
static const char* GRAMMAR = R"GRAM(
Program     -> UseList ItemList
UseList     -> UseDecl UseList | eps
UseDecl     -> USE HEADER
ItemList    -> Item ItemList | eps
Item        -> Type ItemTail | StructDecl
ItemTail    -> func ID ( Params ) Block | mainClass ( ) Block
StructDecl  -> make ID [ FieldList ] ;;
FieldList   -> Type ID ;; FieldList | eps
Params      -> Param ParamsTail | eps
ParamsTail  -> , Param ParamsTail | eps
Param       -> Type ID
Type        -> number | dottednumber | char | flag | word | non | vector < Type > | align < Type > | pair < Type , Type > | join < Type TypeTail >
TypeTail    -> , Type TypeTail | eps
Block       -> [ StmtList ]
StmtList    -> Stmt StmtList | eps
Stmt        -> VarDecl | IdStmt | IfStmt | SwitchStmt | LoopStmt | TryStmt | ReturnStmt | PrintStmt | InputStmt | inc ID ;; | dec ID ;; | break ;; | continue ;; | Block
VarDecl     -> Type ID VarTail ;; | make ID ID ;;
VarTail     -> := Expr | ( Expr ) | eps
IdStmt      -> ID IdTail
IdTail      -> ( Args ) ;; | Access IdEnd ;;
Access      -> { Expr } Access | . ID Access | eps
IdEnd       -> AssignOp Expr | inc | dec
AssignOp    -> := | +:= | -:= | *:= | /:= | %:=
PrintStmt   -> print ( Args ) ;;
InputStmt   -> input ( ID ) ;;
IfStmt      -> chk ( Expr ) Block ElsePart
ElsePart    -> otherwise ElseBody | eps
ElseBody    -> Block | IfStmt
SwitchStmt  -> choose ( Expr ) [ CaseList ]
CaseList    -> CaseClause CaseList | eps
CaseClause  -> case Expr : StmtList | default : StmtList
LoopStmt    -> begin LoopKind
LoopKind    -> for ( ForInit ;; ForCond ;; ForStep ) StmtList endfor | while ( Expr ) StmtList endwhile
ForInit     -> Type ID := Expr | ID := Expr | eps
ForCond     -> Expr | eps
ForStep     -> inc ID | dec ID | ID IdEnd | eps
TryStmt     -> try Block catch Block
ReturnStmt  -> return ReturnVal ;;
ReturnVal   -> Expr | eps
Args        -> Expr ArgsTail | eps
ArgsTail    -> , Expr ArgsTail | eps
Expr        -> OrExpr TernaryOpt
TernaryOpt  -> ? Expr : Expr | eps
OrExpr      -> AndExpr OrRest
OrRest      -> or AndExpr OrRest | eps
AndExpr     -> BitExpr AndRest
AndRest     -> and BitExpr AndRest | eps
BitExpr     -> EqExpr BitRest
BitRest     -> BitOp EqExpr BitRest | eps
BitOp       -> & | ^ | << | >>
EqExpr      -> RelExpr EqRest
EqRest      -> chkEqual RelExpr EqRest | eps
RelExpr     -> AddExpr RelRest
RelRest     -> RelOp AddExpr RelRest | eps
RelOp       -> < | > | <= | >=
AddExpr     -> MulExpr AddRest
AddRest     -> AddOp MulExpr AddRest | eps
AddOp       -> + | -
MulExpr     -> Unary MulRest
MulRest     -> MulOp Unary MulRest | eps
MulOp       -> * | / | %
Unary       -> not Unary | - Unary | ~ Unary | Primary
Primary     -> NUMBER | DOTTEDNUMBER | WORD | CHAR | true | false | Null | ID PrimaryTail | ( ParenBody
PrimaryTail -> ( Args ) | Access
ParenBody   -> ) | Expr ArgsTail )
)GRAM";

// ================================================================ GRAMMAR TABLES
struct Prod { string lhs; vector<string> rhs; };          // empty rhs = epsilon

vector<Prod>   prods;                                      // all productions, in order
vector<string> ntOrder;                                    // non-terminals in order of appearance
set<string>    NT, TERM;                                   // non-terminals / terminals
set<string>    nullableSet;                                // non-terminals that can derive epsilon
map<string, set<string>> FIRST, FOLLOW;                    // FIRST / FOLLOW (without epsilon)
map<string, map<string, int>> M;                           // THE LL(1) TABLE: M[A][a] = production index
map<string, int> epsProd;                                  // index of A -> eps (if any)
vector<string> conflicts;                                  // cells with two productions (should be none)
string START = "Program";

bool isNT(const string& s) { return NT.count(s) > 0; }

string prodText(int i) {
    string s = prods[i].lhs + " ->";
    if (prods[i].rhs.empty()) return s + " ε";
    for (const string& x : prods[i].rhs) s += " " + x;
    return s;
}

// FIRST of the sequence rhs[from..]; returns true if the whole sequence can be empty.
bool firstOfSeq(const vector<string>& rhs, size_t from, set<string>& out) {
    for (size_t i = from; i < rhs.size(); i++) {
        const string& x = rhs[i];
        if (!isNT(x)) { out.insert(x); return false; }
        out.insert(FIRST[x].begin(), FIRST[x].end());
        if (!nullableSet.count(x)) return false;
    }
    return true;
}

void readGrammar() {
    istringstream in(GRAMMAR);
    string line;
    while (getline(in, line)) {
        istringstream ls(line);
        string lhs, arrow;
        if (!(ls >> lhs >> arrow) || arrow != "->") continue;
        if (!NT.count(lhs)) { NT.insert(lhs); ntOrder.push_back(lhs); }
        Prod p{lhs, {}};
        string tok;
        while (ls >> tok) {
            if (tok == "|") { prods.push_back(p); p.rhs.clear(); }
            else if (tok != "eps") p.rhs.push_back(tok);
        }
        prods.push_back(p);
    }
    for (const Prod& p : prods) for (const string& x : p.rhs) if (!NT.count(x)) TERM.insert(x);
    TERM.insert("$");
}

void buildTables() {
    // nullable
    for (bool changed = true; changed;) {
        changed = false;
        for (const Prod& p : prods) {
            if (nullableSet.count(p.lhs)) continue;
            bool all = true;
            for (const string& x : p.rhs) if (!(isNT(x) && nullableSet.count(x))) { all = false; break; }
            if (all) { nullableSet.insert(p.lhs); changed = true; }
        }
    }
    // FIRST
    for (bool changed = true; changed;) {
        changed = false;
        for (const Prod& p : prods) {
            set<string> f; firstOfSeq(p.rhs, 0, f);
            size_t before = FIRST[p.lhs].size();
            FIRST[p.lhs].insert(f.begin(), f.end());
            if (FIRST[p.lhs].size() != before) changed = true;
        }
    }
    // FOLLOW
    FOLLOW[START].insert("$");
    for (bool changed = true; changed;) {
        changed = false;
        for (const Prod& p : prods)
            for (size_t i = 0; i < p.rhs.size(); i++) {
                if (!isNT(p.rhs[i])) continue;
                set<string> f;
                bool rest = firstOfSeq(p.rhs, i + 1, f);
                if (rest) f.insert(FOLLOW[p.lhs].begin(), FOLLOW[p.lhs].end());
                size_t before = FOLLOW[p.rhs[i]].size();
                FOLLOW[p.rhs[i]].insert(f.begin(), f.end());
                if (FOLLOW[p.rhs[i]].size() != before) changed = true;
            }
    }
    // the table
    for (size_t k = 0; k < prods.size(); k++) {
        const Prod& p = prods[k];
        set<string> sel;                                    // SELECT set of the production
        if (firstOfSeq(p.rhs, 0, sel)) {
            sel.insert(FOLLOW[p.lhs].begin(), FOLLOW[p.lhs].end());
            epsProd[p.lhs] = (int)k;
        }
        for (const string& a : sel) {
            auto it = M[p.lhs].find(a);
            if (it != M[p.lhs].end() && it->second != (int)k)
                conflicts.push_back("M[" + p.lhs + ", " + a + "]:  " + prodText(it->second) + "   <->   " + prodText((int)k));
            else M[p.lhs][a] = (int)k;
        }
    }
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
         << "Table:   " << cells << " filled cells.   ";
    if (conflicts.empty()) cout << "No conflicts -> the grammar is LL(1).\n";
    else { cout << conflicts.size() << " CONFLICT(S) -> NOT LL(1):\n"; for (const string& c : conflicts) cout << "  " << c << "\n"; }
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
    readGrammar();
    buildTables();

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
             << "  9) Grammar / table summary (conflict check)\n"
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
