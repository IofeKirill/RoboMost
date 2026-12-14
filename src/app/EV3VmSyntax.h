#pragma once

#include <QHash>
#include <QList>
#include <QString>

namespace EV3VmSyntax {

struct Expression {
    enum class Kind { None, Number, Boolean, String, Name, Call, Unary, Binary, Cast, Conditional, Comparison };
    Kind kind = Kind::None;
    // Literal spelling, identifier/function, operator, or cast type.
    QString text;
    QList<Expression> operands;
    int line = 0;
};

struct Statement {
    enum class Kind {
        Block, Declare, Assign, Expression, If, While, DoWhile, For,
        Break, Continue, Return, Label, Goto
    };
    Kind kind = Kind::Block;
    QString name;
    // Declaration type or assignment operator.
    QString type;
    bool constant = false;
    Expression expression;
    QList<Statement> body;
    QList<Statement> otherwise;
    QList<Statement> setup;
    QList<Statement> update;
    int line = 0;
};

struct Function {
    QString type;
    QList<Statement> parameters;
    QList<Statement> body;
};

struct Program {
    QList<Statement> globals;
    QList<Statement> main;
    QHash<QString, Function> functions;
};

bool parse(const QString &source, Program *program, QString *reason);
bool parseVisualSource(const QString &source, Program *program, QString *reason);

}
