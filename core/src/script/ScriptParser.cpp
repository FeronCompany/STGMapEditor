#include "ScriptAst.h"

#include <cctype>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <utility>
#include <vector>

namespace cec {
namespace core {
namespace detail_pdscript {

std::string ScriptError::format() const {
    if (loc_.source.empty()) return message_;
    std::ostringstream out;
    out << loc_.source << ":" << loc_.line << ":" << loc_.column << ": " << message_;
    return out.str();
}

enum class TokenKind {
    End,
    Identifier,
    Number,
    String,
    KwImport,
    KwPackage,
    KwVar,
    KwVoid,
    KwClass,
    KwLocal,
    KwNew,
    KwReturn,
    KwThis,
    KwSuper,
    KwLambda,
    KwTrue,
    KwFalse,
    KwNull,
    Dollar,
    LBrace,
    RBrace,
    LParen,
    RParen,
    Comma,
    Semicolon,
    Dot,
    Colon,
    ColonColon,
    Assign,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Bang,
    EqualEqual,
    BangEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    AndAnd,
    OrOr
};

struct Token {
    TokenKind kind = TokenKind::End;
    std::string text;
    SourceLoc loc;
};

namespace detail_pdscript_lexer {

bool isIdentifierStart(char c) {
    const unsigned char ch = static_cast<unsigned char>(c);
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch >= 0x80;
}

bool isIdentifierContinue(char c) {
    const unsigned char ch = static_cast<unsigned char>(c);
    return isIdentifierStart(c) || (ch >= '0' && ch <= '9');
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

TokenKind keywordKind(const std::string& text) {
    if (text == "import") return TokenKind::KwImport;
    if (text == "package") return TokenKind::KwPackage;
    if (text == "var") return TokenKind::KwVar;
    if (text == "void") return TokenKind::KwVoid;
    if (text == "class") return TokenKind::KwClass;
    if (text == "local") return TokenKind::KwLocal;
    if (text == "new") return TokenKind::KwNew;
    if (text == "return") return TokenKind::KwReturn;
    if (text == "this") return TokenKind::KwThis;
    if (text == "super") return TokenKind::KwSuper;
    if (text == "lambda") return TokenKind::KwLambda;
    if (text == "true") return TokenKind::KwTrue;
    if (text == "false") return TokenKind::KwFalse;
    if (text == "null") return TokenKind::KwNull;
    return TokenKind::Identifier;
}

class Lexer {
public:
    Lexer(const std::string& source_name, const std::string& source)
        : source_name_(source_name), source_(source) {
        if (source_.size() >= 3 && static_cast<unsigned char>(source_[0]) == 0xEF &&
            static_cast<unsigned char>(source_[1]) == 0xBB && static_cast<unsigned char>(source_[2]) == 0xBF) {
            pos_ = 3;
        }
    }

    std::vector<Token> tokenize() {
        std::vector<Token> tokens;
        while (true) {
            skipSpacesAndComments();
            SourceLoc loc = currentLoc();
            if (pos_ >= source_.size()) {
                tokens.push_back(Token{TokenKind::End, std::string(), loc});
                break;
            }
            const char c = source_[pos_];
            if (isIdentifierStart(c)) {
                tokens.push_back(readIdentifier(loc));
                continue;
            }
            if (isDigit(c)) {
                tokens.push_back(readNumber(loc));
                continue;
            }
            if (c == '"') {
                tokens.push_back(readString(loc));
                continue;
            }
            tokens.push_back(readPunctuation(loc));
        }
        return tokens;
    }

private:
    SourceLoc currentLoc() const { return SourceLoc{source_name_, line_, column_}; }

    char peek(size_t offset = 0) const {
        const size_t index = pos_ + offset;
        if (index >= source_.size()) return '\0';
        return source_[index];
    }

    char advance() {
        const char c = source_[pos_++];
        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        return c;
    }

    void skipSpacesAndComments() {
        while (pos_ < source_.size()) {
            const char c = source_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                advance();
                continue;
            }
            if (c == '#') {
                while (pos_ < source_.size() && source_[pos_] != '\n') advance();
                continue;
            }
            break;
        }
    }

    Token readIdentifier(const SourceLoc& loc) {
        const size_t start = pos_;
        while (pos_ < source_.size() && isIdentifierContinue(source_[pos_])) advance();
        const std::string text = source_.substr(start, pos_ - start);
        return Token{keywordKind(text), text, loc};
    }

    Token readNumber(const SourceLoc& loc) {
        const size_t start = pos_;
        while (pos_ < source_.size() && isDigit(peek())) advance();
        if (peek() == '.' && isDigit(peek(1))) {
            advance();
            while (pos_ < source_.size() && isDigit(peek())) advance();
        }
        if (peek() == 'e' || peek() == 'E') {
            const char next = peek(1);
            const char next2 = peek(2);
            if (isDigit(next) || ((next == '+' || next == '-') && isDigit(next2))) {
                advance();
                if (peek() == '+' || peek() == '-') advance();
                while (pos_ < source_.size() && isDigit(peek())) advance();
            }
        }
        const std::string text = source_.substr(start, pos_ - start);
        return Token{TokenKind::Number, text, loc};
    }

    Token readString(const SourceLoc& loc) {
        advance();
        std::string value;
        while (pos_ < source_.size()) {
            const char c = advance();
            if (c == '"') return Token{TokenKind::String, value, loc};
            if (c == '\n') break;
            if (c != '\\') {
                value.push_back(c);
                continue;
            }
            if (pos_ >= source_.size()) break;
            const char escape = advance();
            switch (escape) {
                case 'n':
                    value.push_back('\n');
                    break;
                case 't':
                    value.push_back('\t');
                    break;
                case 'r':
                    value.push_back('\r');
                    break;
                case '"':
                    value.push_back('"');
                    break;
                case '\'':
                    value.push_back('\'');
                    break;
                case '\\':
                    value.push_back('\\');
                    break;
                default: {
                    SourceLoc escape_loc = currentLoc();
                    escape_loc.column = escape_loc.column > 0 ? escape_loc.column - 1 : 1;
                    throw ScriptError(escape_loc, std::string("unknown escape sequence '\\") + escape + "'");
                }
            }
        }
        throw ScriptError(loc, "unterminated string literal");
    }

    Token readPunctuation(const SourceLoc& loc) {
        const char c = advance();
        switch (c) {
            case '{':
                return Token{TokenKind::LBrace, "{", loc};
            case '}':
                return Token{TokenKind::RBrace, "}", loc};
            case '(':
                return Token{TokenKind::LParen, "(", loc};
            case ')':
                return Token{TokenKind::RParen, ")", loc};
            case ',':
                return Token{TokenKind::Comma, ",", loc};
            case ';':
                return Token{TokenKind::Semicolon, ";", loc};
            case '$':
                return Token{TokenKind::Dollar, "$", loc};
            case '.':
                return Token{TokenKind::Dot, ".", loc};
            case ':':
                if (peek() == ':') {
                    advance();
                    return Token{TokenKind::ColonColon, "::", loc};
                }
                return Token{TokenKind::Colon, ":", loc};
            case '+':
                return Token{TokenKind::Plus, "+", loc};
            case '-':
                return Token{TokenKind::Minus, "-", loc};
            case '*':
                return Token{TokenKind::Star, "*", loc};
            case '/':
                return Token{TokenKind::Slash, "/", loc};
            case '%':
                return Token{TokenKind::Percent, "%", loc};
            case '=':
                if (peek() == '=') {
                    advance();
                    return Token{TokenKind::EqualEqual, "==", loc};
                }
                return Token{TokenKind::Assign, "=", loc};
            case '!':
                if (peek() == '=') {
                    advance();
                    return Token{TokenKind::BangEqual, "!=", loc};
                }
                return Token{TokenKind::Bang, "!", loc};
            case '<':
                if (peek() == '=') {
                    advance();
                    return Token{TokenKind::LessEqual, "<=", loc};
                }
                return Token{TokenKind::Less, "<", loc};
            case '>':
                if (peek() == '=') {
                    advance();
                    return Token{TokenKind::GreaterEqual, ">=", loc};
                }
                return Token{TokenKind::Greater, ">", loc};
            case '&':
                if (peek() == '&') {
                    advance();
                    return Token{TokenKind::AndAnd, "&&", loc};
                }
                break;
            case '|':
                if (peek() == '|') {
                    advance();
                    return Token{TokenKind::OrOr, "||", loc};
                }
                break;
            default:
                break;
        }
        throw ScriptError(loc, std::string("unexpected character '") + c + "'");
    }

    std::string source_name_;
    const std::string& source_;
    size_t pos_ = 0;
    int line_ = 1;
    int column_ = 1;
};

}  // namespace detail_pdscript_lexer

using namespace detail_pdscript_lexer;

class Parser {
public:
    Parser(const std::string& source_name, std::vector<Token> tokens)
        : source_name_(source_name), tokens_(std::move(tokens)) {}

    std::shared_ptr<Module> parseModule() {
        std::shared_ptr<Module> module = std::make_shared<Module>();
        module->source_name = source_name_;
        while (!check(TokenKind::End)) {
            if (check(TokenKind::KwPackage)) {
                parsePackage(module.get());
                continue;
            }
            if (check(TokenKind::KwImport)) {
                parseImport(module.get());
                continue;
            }
            module->items.push_back(parseTopLevelItem());
        }
        return module;
    }

private:
    const Token& peek(size_t offset = 0) const {
        const size_t index = pos_ + offset;
        if (index >= tokens_.size()) return tokens_.back();
        return tokens_[index];
    }

    const Token& advance() {
        const Token& token = peek();
        if (pos_ < tokens_.size()) ++pos_;
        return token;
    }

    bool check(TokenKind kind) const { return peek().kind == kind; }

    bool match(TokenKind kind) {
        if (!check(kind)) return false;
        advance();
        return true;
    }

    const Token& expect(TokenKind kind, const char* what) {
        if (!check(kind)) {
            throw ScriptError(peek().loc, std::string("expected ") + what + ", got '" + tokenText(peek()) + "'");
        }
        return advance();
    }

    static std::string tokenText(const Token& token) {
        return token.kind == TokenKind::End ? std::string("end of file") : token.text;
    }

    void parsePackage(Module* module) {
        const Token& keyword = advance();
        if (!module->package_name.empty()) {
            throw ScriptError(keyword.loc, "duplicate package declaration");
        }
        const Token& name = expect(TokenKind::Identifier, "package name");
        expect(TokenKind::Semicolon, "';' after package name");
        module->package_name = name.text;
        module->package_loc = keyword.loc;
    }

    void parseImport(Module* module) {
        advance();
        const Token& name = expect(TokenKind::Identifier, "import package name");
        expect(TokenKind::Semicolon, "';' after import");
        module->imports.push_back(ImportDecl{name.text, name.loc});
    }

    std::unique_ptr<ModuleItem> parseTopLevelItem() {
        if (check(TokenKind::KwVar)) {
            const bool is_function = peek(1).kind == TokenKind::Identifier && peek(2).kind == TokenKind::LParen;
            if (is_function) {
                std::unique_ptr<ModuleItem> item = std::make_unique<ModuleItem>(ModuleItem::Kind::Function);
                item->function = parseFunction(true);
                return item;
            }
            std::unique_ptr<ModuleItem> item = std::make_unique<ModuleItem>(ModuleItem::Kind::Global);
            item->global = parseGlobal();
            return item;
        }
        if (check(TokenKind::KwVoid)) {
            std::unique_ptr<ModuleItem> item = std::make_unique<ModuleItem>(ModuleItem::Kind::Function);
            item->function = parseFunction(false);
            return item;
        }
        if (check(TokenKind::KwClass)) {
            std::unique_ptr<ModuleItem> item = std::make_unique<ModuleItem>(ModuleItem::Kind::Class);
            item->klass = parseClass();
            return item;
        }
        std::unique_ptr<ModuleItem> item = std::make_unique<ModuleItem>(ModuleItem::Kind::Statement);
        item->statement = parseStatement();
        return item;
    }

    std::unique_ptr<GlobalDecl> parseGlobal() {
        const Token& keyword = advance();
        const Token& name = expect(TokenKind::Identifier, "global variable name");
        std::unique_ptr<GlobalDecl> global = std::make_unique<GlobalDecl>();
        global->name = name.text;
        global->loc = keyword.loc;
        if (match(TokenKind::Assign)) global->initializer = parseExpression();
        expect(TokenKind::Semicolon, "';' after global variable declaration");
        return global;
    }

    std::unique_ptr<FunctionDecl> parseFunction(bool returns_value) {
        advance();
        const Token& name = expect(TokenKind::Identifier, "function name");
        std::unique_ptr<FunctionDecl> function = std::make_unique<FunctionDecl>();
        function->name = name.text;
        function->returns_value = returns_value;
        function->loc = name.loc;
        expect(TokenKind::LParen, "'(' after function name");
        parseParameterList(&function->params);
        expect(TokenKind::RParen, "')' after parameter list");
        parseBlock(&function->body);
        return function;
    }

    void parseParameterList(std::vector<ParamDecl>* params) {
        if (check(TokenKind::RParen)) return;
        while (true) {
            const Token& param = expect(TokenKind::Identifier, "parameter name");
            for (const ParamDecl& existing : *params) {
                if (existing.name == param.text) {
                    throw ScriptError(param.loc, "duplicate parameter '" + param.text + "'");
                }
            }
            params->push_back(ParamDecl{param.text, param.loc});
            if (match(TokenKind::Comma)) continue;
            break;
        }
    }

    void parseBlock(std::vector<StmtPtr>* body) {
        expect(TokenKind::LBrace, "'{'");
        while (!check(TokenKind::RBrace)) {
            if (check(TokenKind::End)) throw ScriptError(peek().loc, "unterminated block");
            body->push_back(parseStatement());
        }
        expect(TokenKind::RBrace, "'}'");
    }

    std::unique_ptr<ClassDecl> parseClass() {
        advance();
        const Token& name = expect(TokenKind::Identifier, "class name");
        std::unique_ptr<ClassDecl> klass = std::make_unique<ClassDecl>();
        klass->name = name.text;
        klass->loc = name.loc;
        // 单继承：class A : Base 或 class A : package::Base。
        if (match(TokenKind::Colon)) {
            const Token& base_first = expect(TokenKind::Identifier, "base class name after ':'");
            if (match(TokenKind::ColonColon)) {
                const Token& base_second = expect(TokenKind::Identifier, "base class name after '::'");
                klass->base_qualifier = base_first.text;
                klass->base_name = base_second.text;
            } else {
                klass->base_name = base_first.text;
            }
            if (check(TokenKind::Comma)) {
                throw ScriptError(peek().loc, "multiple inheritance is not supported");
            }
        }
        expect(TokenKind::LBrace, "'{' after class name");
        while (!check(TokenKind::RBrace)) {
            if (check(TokenKind::End)) throw ScriptError(peek().loc, "unterminated class body");
            // 编辑器类数据块：pdclass { ... } 直接写在 class 内；运行时忽略，由编辑器解析。
            if (check(TokenKind::Identifier) && peek().text == "pdclass" && peek(1).kind == TokenKind::LBrace) {
                advance();
                advance();
                int depth = 1;
                while (depth > 0) {
                    if (check(TokenKind::End)) throw ScriptError(peek().loc, "unterminated pdclass block");
                    if (check(TokenKind::LBrace)) {
                        ++depth;
                    } else if (check(TokenKind::RBrace)) {
                        --depth;
                    }
                    advance();
                }
                continue;
            }
            if (check(TokenKind::KwVar) && peek(1).kind == TokenKind::Identifier &&
                peek(2).kind == TokenKind::LParen) {
                std::unique_ptr<FunctionDecl> method = parseFunction(true);
                addMethod(klass.get(), std::move(method));
                continue;
            }
            if (check(TokenKind::KwVoid)) {
                std::unique_ptr<FunctionDecl> method = parseFunction(false);
                addMethod(klass.get(), std::move(method));
                continue;
            }
            if (check(TokenKind::KwVar)) {
                const Token& keyword = advance();
                const Token& field_name = expect(TokenKind::Identifier, "field name");
                for (const FieldDecl& existing : klass->fields) {
                    if (existing.name == field_name.text) {
                        throw ScriptError(field_name.loc, "duplicate field '" + field_name.text + "'");
                    }
                }
                for (const std::unique_ptr<FunctionDecl>& existing_method : klass->methods) {
                    if (existing_method && existing_method->name == field_name.text) {
                        throw ScriptError(field_name.loc, "member '" + field_name.text + "' conflicts with method");
                    }
                }
                FieldDecl field;
                field.name = field_name.text;
                field.loc = keyword.loc;
                if (match(TokenKind::Assign)) field.initializer = parseExpression();
                expect(TokenKind::Semicolon, "';' after field declaration");
                klass->fields.push_back(std::move(field));
                continue;
            }
            // 类成员参数初始化（嵌套属性）：owner.member = value; 例如 static_mesh_1.offset = { 0, 0, 0 };
            if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Dot &&
                peek(2).kind == TokenKind::Identifier && peek(3).kind == TokenKind::Assign) {
                const Token& owner = advance();
                advance();  // '.'
                const Token& member = expect(TokenKind::Identifier, "member property name");
                const std::string field_name = owner.text + "." + member.text;
                advance();  // '='
                for (const FieldDecl& existing : klass->fields) {
                    if (existing.name == field_name) {
                        throw ScriptError(owner.loc, "duplicate field '" + field_name + "'");
                    }
                }
                for (const std::unique_ptr<FunctionDecl>& existing_method : klass->methods) {
                    if (existing_method && existing_method->name == field_name) {
                        throw ScriptError(owner.loc, "member '" + field_name + "' conflicts with method");
                    }
                }
                FieldDecl field;
                field.name = field_name;
                field.loc = owner.loc;
                field.initializer = parseExpression();
                expect(TokenKind::Semicolon, "';' after member initializer");
                klass->fields.push_back(std::move(field));
                continue;
            }
            // 类成员参数初始化：name = value; / name = { a, b, c, d };
            if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Assign) {
                const Token& field_name = advance();
                advance();  // '='
                for (const FieldDecl& existing : klass->fields) {
                    if (existing.name == field_name.text) {
                        throw ScriptError(field_name.loc, "duplicate field '" + field_name.text + "'");
                    }
                }
                for (const std::unique_ptr<FunctionDecl>& existing_method : klass->methods) {
                    if (existing_method && existing_method->name == field_name.text) {
                        throw ScriptError(field_name.loc, "member '" + field_name.text + "' conflicts with method");
                    }
                }
                FieldDecl field;
                field.name = field_name.text;
                field.loc = field_name.loc;
                field.initializer = parseExpression();
                expect(TokenKind::Semicolon, "';' after member initializer");
                klass->fields.push_back(std::move(field));
                continue;
            }
            // pdclass 强类型字段声明：TypeName fieldName;（如 StaticMeshComponent static_mesh_1;）
            if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Identifier &&
                (peek(2).kind == TokenKind::Semicolon || peek(2).kind == TokenKind::Assign)) {
                const Token& type_token = advance();
                const Token& field_name = expect(TokenKind::Identifier, "field name");
                for (const FieldDecl& existing : klass->fields) {
                    if (existing.name == field_name.text) {
                        throw ScriptError(field_name.loc, "duplicate field '" + field_name.text + "'");
                    }
                }
                for (const std::unique_ptr<FunctionDecl>& existing_method : klass->methods) {
                    if (existing_method && existing_method->name == field_name.text) {
                        throw ScriptError(field_name.loc, "member '" + field_name.text + "' conflicts with method");
                    }
                }
                FieldDecl field;
                field.name = field_name.text;
                field.declared_type = type_token.text;
                field.loc = type_token.loc;
                if (match(TokenKind::Assign)) field.initializer = parseExpression();
                expect(TokenKind::Semicolon, "';' after field declaration");
                klass->fields.push_back(std::move(field));
                continue;
            }
            throw ScriptError(peek().loc, "expected field or method declaration, got '" + tokenText(peek()) + "'");
        }
        expect(TokenKind::RBrace, "'}' after class body");
        return klass;
    }

    void addMethod(ClassDecl* klass, std::unique_ptr<FunctionDecl> method) {
        for (const FieldDecl& field : klass->fields) {
            if (field.name == method->name) {
                throw ScriptError(method->loc, "member '" + method->name + "' conflicts with field");
            }
        }
        for (const std::unique_ptr<FunctionDecl>& existing : klass->methods) {
            if (existing->name == method->name) {
                throw ScriptError(method->loc, "duplicate method '" + method->name + "'");
            }
        }
        klass->methods.push_back(std::move(method));
    }

    StmtPtr parseStatement() {
        if (check(TokenKind::KwLocal)) {
            const Token& keyword = advance();
            const Token& name = expect(TokenKind::Identifier, "local variable name");
            StmtPtr stmt = std::make_unique<Stmt>(StmtKind::LocalDecl, keyword.loc);
            stmt->name = name.text;
            if (match(TokenKind::Assign)) stmt->value = parseExpression();
            expect(TokenKind::Semicolon, "';' after local variable declaration");
            return stmt;
        }
        if (check(TokenKind::KwReturn)) {
            const Token& keyword = advance();
            StmtPtr stmt = std::make_unique<Stmt>(StmtKind::Return, keyword.loc);
            if (!check(TokenKind::Semicolon)) stmt->value = parseExpression();
            expect(TokenKind::Semicolon, "';' after return");
            return stmt;
        }
        ExprPtr first = parseExpression();
        if (match(TokenKind::Assign)) {
            const SourceLoc loc = first->loc;
            ExprPtr value = parseExpression();
            expect(TokenKind::Semicolon, "';' after assignment");
            StmtPtr stmt = std::make_unique<Stmt>(StmtKind::Assign, loc);
            stmt->target = std::move(first);
            stmt->value = std::move(value);
            return stmt;
        }
        expect(TokenKind::Semicolon, "';' after expression");
        const SourceLoc loc = first->loc;
        StmtPtr stmt = std::make_unique<Stmt>(StmtKind::ExprStmt, loc);
        stmt->value = std::move(first);
        return stmt;
    }

    ExprPtr parseExpression() { return parseOr(); }

    ExprPtr makeBinary(const Token& op, ExprPtr left, ExprPtr right) {
        std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Binary, op.loc);
        expr->op = op.text;
        expr->left = std::move(left);
        expr->right = std::move(right);
        return expr;
    }

    ExprPtr parseOr() {
        ExprPtr left = parseAnd();
        while (check(TokenKind::OrOr)) {
            const Token& op = advance();
            ExprPtr right = parseAnd();
            left = makeBinary(op, std::move(left), std::move(right));
        }
        return left;
    }

    ExprPtr parseAnd() {
        ExprPtr left = parseEquality();
        while (check(TokenKind::AndAnd)) {
            const Token& op = advance();
            ExprPtr right = parseEquality();
            left = makeBinary(op, std::move(left), std::move(right));
        }
        return left;
    }

    ExprPtr parseEquality() {
        ExprPtr left = parseComparison();
        while (check(TokenKind::EqualEqual) || check(TokenKind::BangEqual)) {
            const Token& op = advance();
            ExprPtr right = parseComparison();
            left = makeBinary(op, std::move(left), std::move(right));
        }
        return left;
    }

    ExprPtr parseComparison() {
        ExprPtr left = parseAdditive();
        while (check(TokenKind::Less) || check(TokenKind::LessEqual) || check(TokenKind::Greater) ||
               check(TokenKind::GreaterEqual)) {
            const Token& op = advance();
            ExprPtr right = parseAdditive();
            left = makeBinary(op, std::move(left), std::move(right));
        }
        return left;
    }

    ExprPtr parseAdditive() {
        ExprPtr left = parseMultiplicative();
        while (check(TokenKind::Plus) || check(TokenKind::Minus)) {
            const Token& op = advance();
            ExprPtr right = parseMultiplicative();
            left = makeBinary(op, std::move(left), std::move(right));
        }
        return left;
    }

    ExprPtr parseMultiplicative() {
        ExprPtr left = parseUnary();
        while (check(TokenKind::Star) || check(TokenKind::Slash) || check(TokenKind::Percent)) {
            const Token& op = advance();
            ExprPtr right = parseUnary();
            left = makeBinary(op, std::move(left), std::move(right));
        }
        return left;
    }

    ExprPtr parseUnary() {
        if (check(TokenKind::Minus) || check(TokenKind::Bang)) {
            const Token& op = advance();
            ExprPtr operand = parseUnary();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Unary, op.loc);
            expr->op = op.text;
            expr->left = std::move(operand);
            return expr;
        }
        return parsePostfix();
    }

    ExprPtr parsePostfix() {
        ExprPtr expr = parsePrimary();
        while (true) {
            if (check(TokenKind::Dot)) {
                const Token& dot = advance();
                const Token& member = expect(TokenKind::Identifier, "member name");
                std::unique_ptr<Expr> member_expr = std::make_unique<Expr>(ExprKind::Member, dot.loc);
                member_expr->name = member.text;
                member_expr->left = std::move(expr);
                expr = std::move(member_expr);
                continue;
            }
            if (check(TokenKind::LParen)) {
                const Token& paren = advance();
                std::unique_ptr<Expr> call = std::make_unique<Expr>(ExprKind::Call, paren.loc);
                call->left = std::move(expr);
                parseArgumentList(&call->arguments);
                expect(TokenKind::RParen, "')' after arguments");
                expr = std::move(call);
                continue;
            }
            break;
        }
        return expr;
    }

    void parseArgumentList(std::vector<ExprPtr>* arguments) {
        if (check(TokenKind::RParen)) return;
        while (true) {
            arguments->push_back(parseExpression());
            if (match(TokenKind::Comma)) continue;
            break;
        }
    }

    ExprPtr parsePrimary() {
        if (check(TokenKind::Number)) {
            const Token& token = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Literal, token.loc);
            expr->literal = parseNumberLiteral(token);
            return expr;
        }
        if (check(TokenKind::String)) {
            const Token& token = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Literal, token.loc);
            expr->literal = ScriptValue(token.text);
            return expr;
        }
        if (check(TokenKind::KwTrue) || check(TokenKind::KwFalse)) {
            const Token& token = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Literal, token.loc);
            expr->literal = ScriptValue(token.kind == TokenKind::KwTrue);
            return expr;
        }
        if (check(TokenKind::KwNull)) {
            const Token& token = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Literal, token.loc);
            expr->literal = ScriptValue();
            return expr;
        }
        if (check(TokenKind::KwThis)) {
            const Token& token = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Identifier, token.loc);
            expr->name = "this";
            return expr;
        }
        if (check(TokenKind::KwSuper)) {
            const Token& token = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Identifier, token.loc);
            expr->name = "super";
            return expr;
        }
        if (check(TokenKind::KwLambda)) {
            const Token& keyword = advance();
            std::shared_ptr<LambdaDecl> lambda = std::make_shared<LambdaDecl>();
            lambda->loc = keyword.loc;
            if (match(TokenKind::LParen)) {
                parseParameterList(&lambda->params);
                expect(TokenKind::RParen, "')' after lambda parameters");
            }
            parseBlock(&lambda->body);
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Lambda, keyword.loc);
            expr->lambda = std::move(lambda);
            return expr;
        }
        if (check(TokenKind::ColonColon)) {
            const Token& scope = advance();
            const Token& name = expect(TokenKind::Identifier, "system function name after '::'");
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Qualified, scope.loc);
            expr->system_qualified = true;
            expr->name = name.text;
            return expr;
        }
        if (check(TokenKind::Dollar)) {
            // 父类作用域调用：$::method(...)（父脚本类方法或父 C++ 类原生方法）。
            const Token& dollar = advance();
            expect(TokenKind::ColonColon, "'::' after '$'");
            const Token& name = expect(TokenKind::Identifier, "parent function name after '$::'");
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Qualified, dollar.loc);
            expr->qualifier = "$";
            expr->name = name.text;
            return expr;
        }
        if (check(TokenKind::Identifier)) {
            const Token& token = advance();
            if (match(TokenKind::ColonColon)) {
                const Token& name = expect(TokenKind::Identifier, "symbol name after '::'");
                std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Qualified, token.loc);
                expr->qualifier = token.text;
                expr->name = name.text;
                return expr;
            }
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::Identifier, token.loc);
            expr->name = token.text;
            return expr;
        }
        if (check(TokenKind::KwNew)) {
            const Token& keyword = advance();
            const Token& first_name = expect(TokenKind::Identifier, "class name after 'new'");
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::New, keyword.loc);
            if (match(TokenKind::ColonColon)) {
                const Token& class_name = expect(TokenKind::Identifier, "class name after '::'");
                expr->qualifier = first_name.text;
                expr->name = class_name.text;
            } else {
                expr->name = first_name.text;
            }
            if (match(TokenKind::LParen)) {
                parseArgumentList(&expr->arguments);
                expect(TokenKind::RParen, "')' after constructor arguments");
            }
            return expr;
        }
        if (check(TokenKind::LBrace)) {
            // 类成员初始化用列表字面量：{ xxx, yyy, zzz, ooo }。
            const Token& brace = advance();
            std::unique_ptr<Expr> expr = std::make_unique<Expr>(ExprKind::ArrayLiteral, brace.loc);
            if (!check(TokenKind::RBrace)) {
                while (true) {
                    expr->arguments.push_back(parseExpression());
                    if (match(TokenKind::Comma)) {
                        if (check(TokenKind::RBrace)) break;
                        continue;
                    }
                    break;
                }
            }
            expect(TokenKind::RBrace, "'}' after list initializer");
            return expr;
        }
        if (check(TokenKind::LParen)) {
            advance();
            ExprPtr expr = parseExpression();
            expect(TokenKind::RParen, "')'");
            return expr;
        }
        throw ScriptError(peek().loc, "unexpected token in expression: '" + tokenText(peek()) + "'");
    }

    static ScriptValue parseNumberLiteral(const Token& token) {
        const std::string& text = token.text;
        if (text.find('.') != std::string::npos || text.find('e') != std::string::npos ||
            text.find('E') != std::string::npos) {
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            if (end == text.c_str() || *end != '\0') {
                throw ScriptError(token.loc, "invalid number literal '" + text + "'");
            }
            return ScriptValue(value);
        }
        char* end = nullptr;
        const long long value = std::strtoll(text.c_str(), &end, 10);
        if (end == text.c_str() || *end != '\0') {
            throw ScriptError(token.loc, "invalid integer literal '" + text + "'");
        }
        return ScriptValue(value);
    }

    std::string source_name_;
    std::vector<Token> tokens_;
    size_t pos_ = 0;
};

std::shared_ptr<Module> parseScriptModule(const std::string& source_name, const std::string& source) {
    Lexer lexer(source_name, source);
    std::vector<Token> tokens = lexer.tokenize();
    Parser parser(source_name, std::move(tokens));
    return parser.parseModule();
}

bool scanScriptPackageName(const std::string& source, std::string* out_name) {
    try {
        Lexer lexer(std::string(), source);
        const std::vector<Token> tokens = lexer.tokenize();
        for (size_t i = 0; i + 2 < tokens.size(); ++i) {
            if (tokens[i].kind == TokenKind::KwPackage && tokens[i + 1].kind == TokenKind::Identifier &&
                tokens[i + 2].kind == TokenKind::Semicolon) {
                if (out_name) *out_name = tokens[i + 1].text;
                return true;
            }
        }
    } catch (const ScriptError&) {
        return false;
    }
    return false;
}

}  // namespace detail_pdscript
}  // namespace core
}  // namespace cec
