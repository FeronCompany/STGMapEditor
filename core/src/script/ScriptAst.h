#pragma once

#include <memory>
#include <string>
#include <vector>

#include "script/ScriptValue.h"

namespace cec {
namespace core {
namespace detail_pdscript {

// 源码定位信息：文件名与行列号，行列号从 1 开始。
struct SourceLoc {
    std::string source;
    int line = 1;
    int column = 1;
};

// 词法、语法与运行时错误，format 输出 file:line:column: message。
class ScriptError {
public:
    ScriptError(const SourceLoc& loc, const std::string& message) : loc_(loc), message_(message) {}
    const SourceLoc& location() const { return loc_; }
    const std::string& message() const { return message_; }
    std::string format() const;

private:
    SourceLoc loc_;
    std::string message_;
};

struct LambdaDecl;

enum class ExprKind { Literal, Identifier, Qualified, Unary, Binary, Call, Member, New, Lambda, ArrayLiteral };

struct Expr {
    Expr(ExprKind expr_kind, const SourceLoc& expr_loc) : kind(expr_kind), loc(expr_loc) {}

    ExprKind kind;
    SourceLoc loc;
    ScriptValue literal;
    std::string name;
    std::string qualifier;
    bool system_qualified = false;
    std::string op;
    std::unique_ptr<Expr> left;
    std::unique_ptr<Expr> right;
    std::vector<std::unique_ptr<Expr>> arguments;
    std::shared_ptr<LambdaDecl> lambda;
};

using ExprPtr = std::unique_ptr<Expr>;

enum class StmtKind { LocalDecl, Return, ExprStmt, Assign };

struct Stmt {
    Stmt(StmtKind stmt_kind, const SourceLoc& stmt_loc) : kind(stmt_kind), loc(stmt_loc) {}

    StmtKind kind;
    SourceLoc loc;
    std::string name;
    ExprPtr target;
    ExprPtr value;
};

using StmtPtr = std::unique_ptr<Stmt>;

struct ParamDecl {
    std::string name;
    SourceLoc loc;
};

struct FunctionDecl {
    std::string name;
    bool returns_value = true;
    SourceLoc loc;
    std::vector<ParamDecl> params;
    std::vector<StmtPtr> body;
};

struct LambdaDecl {
    SourceLoc loc;
    std::vector<ParamDecl> params;
    std::vector<StmtPtr> body;
};

struct FieldDecl {
    std::string name;
    // 可选的显式类型声明（如 `StaticMeshComponent static_mesh_1;`）；
    // 传统 `var name` 字段该字段为空。
    std::string declared_type;
    SourceLoc loc;
    ExprPtr initializer;
};

struct ClassDecl {
    std::string name;
    SourceLoc loc;
    // 可选单继承基类：base_name 可为脚本类或 C++ 类；base_qualifier 为包名限定。
    std::string base_qualifier;
    std::string base_name;
    std::vector<FieldDecl> fields;
    std::vector<std::unique_ptr<FunctionDecl>> methods;
};

struct GlobalDecl {
    std::string name;
    SourceLoc loc;
    ExprPtr initializer;
};

struct ModuleItem {
    enum class Kind { Function, Class, Global, Statement };

    explicit ModuleItem(Kind item_kind) : kind(item_kind) {}

    Kind kind;
    std::unique_ptr<FunctionDecl> function;
    std::unique_ptr<ClassDecl> klass;
    std::unique_ptr<GlobalDecl> global;
    StmtPtr statement;
};

struct ImportDecl {
    std::string name;
    SourceLoc loc;
};

struct Module {
    std::string source_name;
    std::string package_name;
    SourceLoc package_loc;
    std::vector<ImportDecl> imports;
    std::vector<std::unique_ptr<ModuleItem>> items;
};

// 解析完整脚本源码并返回模块 AST；语法错误抛出 ScriptError。
std::shared_ptr<Module> parseScriptModule(const std::string& source_name, const std::string& source);
// 轻量扫描脚本的 package 声明名，用于 import 解析。
bool scanScriptPackageName(const std::string& source, std::string* out_name);

}  // namespace detail_pdscript
}  // namespace core
}  // namespace cec
