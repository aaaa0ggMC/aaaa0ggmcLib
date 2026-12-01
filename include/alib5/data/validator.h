/**
 * @file validator.h
 * @brief Schema Validator for ALib5 AData / ALib5 AData 的 Schema 校验器
 *
 * @details
 * English: This file provides the `Validator` structure used to validate `AData` nodes against
 * predefined schemas. It supports type restrictions, length/range constraints, enumerations,
 * default value injections, conflict overrides, and custom validation hooks.
 *
 * Chinese: 本文件提供了 `Validator` 结构，用于根据预定义的 schema 对 `AData` 节点进行校验。
 * 它支持类型限制、长度/数值范围约束、枚举、默认值注入、冲突覆盖以及自定义校验钩子函数。
 */

#ifndef ALIB5_ADATA_VALIDATOR
#define ALIB5_ADATA_VALIDATOR

#include <alib5/data/kernel.h>
#include <alib5/aparser.h>
#include <format>
#include <optional>
#include <functional>

namespace alib5 {

    /**
     * @brief Magic key used to constrain an object in the schema.
     * 
     * @par Original Comments:
     * English: Magic key to constrain the object in the schema.
     * Chinese: 在schema里面约束object的magic key
     */
    constexpr std::string_view magic_key_for_schema_restr = "[ALIB5_OBJ]";

    /**
     * @brief AData structure validator supporting schema compilation, validation, and default injection. / AData 结构校验器，支持 Schema 编译、校验与默认值注入。
     *
     * @par Validator DSL EBNF Grammar
     * Grounded directly in `Validator::from_adata`, `parse_restriction`, and `Parser::parse` (`modules/alib5/data/validator.cpp`, `modules/alib5/aparser.cpp`):
     * @code{.bnf}
     * (* 1. AData Schema Document Structure — parsed by Validator::from_adata *)
     * schema-doc      = schema-node ;
     * schema-node     = null-node
     *                 | restriction-str
     *                 | array-schema
     *                 | object-schema ;
     *
     * null-node       = (* AData::TNull: skipped, leaves Node unchanged *) ;
     * restriction-str = (* AData::TValue string parsed as restriction-expr *) ;
     *
     * (* Array node: length >= 1, element[0] must be TValue *)
     * array-schema    = "[" , restriction-str , "]"
     *                 | "[" , list-kw , "," , restriction-str , [ "," , list-tail ] , "]"
     *                 | "[" , restriction-str , "," , list-tail , "]"   (* shorthand LIST when elem[0] != LIST/TUPLE *)
     *                 | "[" , tuple-kw , "," , schema-node , { "," , schema-node } , "]" ;
     * list-tail       = default-value   (* when parsed TYPE != ARRAY: scalar/object/null validated against TYPE & ENUM *)
     *                 | schema-node ;   (* when parsed TYPE == ARRAY: recursive element schema -> array_subs[0] *)
     *
     * (* Object node: optional [ALIB5_OBJ] magic key constrains the object itself *)
     * object-schema   = "{" , [ obj-magic-pair , "," ] , { member-pair } , "}" ;
     * obj-magic-pair  = '"[ALIB5_OBJ]"' , ":" , restriction-str ;  (* TYPE must remain NONE or OBJECT *)
     * member-pair     = string-key , ":" , schema-node ;
     *
     * (* Keywords in array[0] are ASCII case-insensitive *)
     * list-kw         = (* case-insensitive *) "LIST" ;
     * tuple-kw        = (* case-insensitive *) "TUPLE" ;
     *
     * (* 2. Restriction Expression String — tokenized by Parser::parse and parsed by parse_restriction *)
     * (* Lexical rules:
     *    - Whitespace separates tokens; double-quoted strings "..." support '\' escapes and keep spaces.
     *    - '(' and ')' are Parser metacharacters and are split into standalone tokens automatically.
     *    - All directive keywords and type names are ASCII case-insensitive. *)
     * restriction-expr = [ directive , { directive } ] ;
     * directive        = kw-optional
     *                  | kw-required
     *                  | kw-override-conflict
     *                  | type-directive
     *                  | validate-directive
     *                  | enum-directive
     *                  | min-directive
     *                  | max-directive ;
     *
     * kw-optional          = (* case-insensitive *) "OPTIONAL" ;
     * kw-required          = (* case-insensitive *) "REQUIRED" ;
     * kw-override-conflict = (* case-insensitive *) "OVERRIDE_CONFLICT" ;
     *
     * type-directive   = (* case-insensitive *) "TYPE" , type-name ;
     * type-name        = (* case-insensitive *)
     *                    ( "NONE" | "NULL" | "INT" | "DOUBLE" | "STRING"
     *                    | "VALUE" | "OBJECT" | "ARRAY" | "BOOL" ) ;
     *
     * validate-directive = (* case-insensitive *) "VALIDATE" , method-token , [ "(" , { arg-token } , ")" ] ;
     * enum-directive     = (* case-insensitive *) "ENUM" , "(" , { enum-item } , ")" ;
     *                    (* Coerces TYPE NONE/VALUE -> STRING; rejects any other TYPE *)
     * min-directive      = (* case-insensitive *) "MIN" , number-token ;
     * max-directive      = (* case-insensitive *) "MAX" , number-token ;
     *                    (* number-token must satisfy expect<double>(); when both present, MIN <= MAX *)
     *
     * method-token     = token ;              (* any non-empty Parser token *)
     * arg-token        = token - ")" ;        (* any Parser token except ")" *)
     * enum-item        = token - ")" ;        (* any Parser token except ")" *)
     * number-token     = token ;              (* parseable as double *)
     * @endcode
     *
     * @note PMR & Thread-safety / 内存与线程安全:
     *       `Validator` binds its schema tree (`root`), `activated_validates_str_pool`, and `validates` map
     *       to the injected `std::pmr::memory_resource*`. Not thread-safe during `from_adata()` or
     *       `emplace_validate_method()`; concurrent read-only validation should give each thread its own `Result`
     *       and avoid mutating `doc` across threads.
     *
     * @par Original Comments:
     * English: Validator.
     * Chinese: 校验器
     */
    struct ALIB5_API Validator {
        
        /**
         * @brief Represents a validation rule node within the schema tree.
         */
        struct ALIB5_API Node {
            /**
             * @brief Defines strict type constraints for the current node.
             * 
             * @par Original Comments:
             * English: RValue actually has higher priority than string/int/double/bool.
             * Chinese: 其实优先级大于string int double bool
             */
            enum TypeRestrict {
                RNone,
                RNull,
                RValue, 
                RString,
                RInt,
                RDouble,
                RBool,
                RArray,
                RObject
            };

            /**
             * @brief Indicates if the node is required.
             * 
             * @par Original Comments:
             * English: Whether it is required. If required, it will either report an error or construct with a default value. If not required, default value filling will not be performed.
             * Chinese: 是否必要,如果必要,则要么报错要么默认值构造,如果不必要,那么不会进行默认值填充
             */
            bool required;
            
            TypeRestrict type_restrict;
            
            /**
             * @brief Minimum boundary limit.
             * 
             * @par Original Comments:
             * English: For ARRAY, limits the length; for Object, limits the number of members. <0 means no requirement.
             * Chinese: 对于ARRAY,限制长度,对于Object,限制成员数量. <0表示没有要求
             */
            dvalue_t min_length;
            
            /**
             * @brief Maximum boundary limit.
             */
            dvalue_t max_length;

            /**
             * @brief Represents a custom validation method call.
             * 
             * @par Original Comments:
             * English: Validators, arranged in order. Validators can actually modify nodes. string_view points to activated_pool.
             * Chinese: 校验器,依次排列,其实校验器也能修改节点,string_view指向activated_pool
             */
            struct Validate {
                std::string_view method;
                std::pmr::vector<std::pmr::string> args;

                Validate(std::pmr::memory_resource* __a) : args(__a) {}
                
                Validate(const Validate& other, std::pmr::memory_resource* __a)
                : method(other.method), args(other.args, __a) {}

                Validate(const Validate&) = default;
                Validate(Validate&&) ALIB5_NOEXCEPT = default;
                Validate& operator=(const Validate&) = default;
                Validate& operator=(Validate&&) ALIB5_NOEXCEPT = default;
            };

            std::pmr::vector<Validate> validates;
            
            /**
             * @brief The default value to fall back to if absent or mismatched.
             * 
             * @par Original Comments:
             * English: For a type, the default value is just the default value. For an array, the default value is the default value of its children.
             * Chinese: 对于类型,默认值就是默认值. 对于数组,默认值是子的默认值
             */
            std::optional<dadata_t> default_value;
            
            /**
             * @brief Permitted enumeration values.
             * 
             * @par Original Comments:
             * English: Restricted enum values.
             * Chinese: 限定的枚举值
             */
            std::pmr::unordered_set<
                std::pmr::string,
                detail::TransparentStringHash,
                detail::TransparentStringEqual    
            > enums;

            /**
             * @brief Sub-node rules for Object children.
             * 
             * @par Original Comments:
             * English: Validator does not have high performance requirements, so a more convenient storage method is chosen. Validates child nodes, acts only on Object.
             * Chinese: validate对性能要求没那么高,选择更加方便的存储方式. 校验子节点,仅作用于Object
             */
            std::pmr::unordered_map<std::pmr::string, Node> children;
            
            /**
             * @brief Sub-node rules for Array elements.
             * 
             * @par Original Comments:
             * English: If the type is ARRAY, this is what is validated.
             * Chinese: 类型为ARRAY,那么校验的是这个
             */
            std::pmr::vector<Node> array_subs;
            
            /**
             * @brief Differentiates between strict positional tuples and homogeneous lists.
             * 
             * @par Original Comments:
             * English: Since ARRAY is divided into tuple and list, this serves as an identifier.
             * Chinese: 因为ARRAY分tuple和list,这个作为标识
             */
            bool is_tuple;
            
            /**
             * @brief If true, overrides conflicting data types with the default value instead of erroring out.
             * 
             * @par Original Comments:
             * English: If a default value exists, override when conflicting.
             * Chinese: 如果存在默认值,那么冲突的时候覆盖
             */
            bool override_if_conflict;
            
            Node(std::pmr::memory_resource* __a = std::pmr::get_default_resource())
            : min_length(__a)
            , max_length(__a)
            , validates(__a)
            , default_value(std::nullopt)
            , enums(__a)
            , children(__a)
            , array_subs(__a) {
                reset();
            }

            Node(const Node& __other, std::pmr::memory_resource* __a)
            : required(__other.required)
            , type_restrict(__other.type_restrict)
            , min_length(__other.min_length, __a)
            , max_length(__other.max_length, __a)
            , validates(__a)
            , default_value(std::nullopt)
            , enums(__other.enums, __a)
            , children(__other.children, __a)
            , array_subs(__other.array_subs, __a)
            , is_tuple(__other.is_tuple)
            , override_if_conflict(__other.override_if_conflict) {
                validates.reserve(__other.validates.size());
                for(auto& __v : __other.validates) validates.emplace_back(__v, __a);
                if(__other.default_value) default_value.emplace(*__other.default_value, __a);
            }

            Node(const Node& __other)
            : Node(__other, __other.validates.get_allocator().resource()) {}
            
            Node(Node&& __other) ALIB5_NOEXCEPT
            : required(__other.required)
            , type_restrict(__other.type_restrict)
            , min_length(std::move(__other.min_length))
            , max_length(std::move(__other.max_length))
            , validates(std::move(__other.validates))
            , default_value(std::move(__other.default_value))
            , enums(std::move(__other.enums))
            , children(std::move(__other.children))
            , array_subs(std::move(__other.array_subs))
            , is_tuple(__other.is_tuple)
            , override_if_conflict(__other.override_if_conflict) {}

            Node& operator=(Node&&) ALIB5_NOEXCEPT = default;

            /**
             * @brief Explicit copy assignment keeping target PMR allocator for default_value.
             */
            Node& operator=(const Node& other) {
                if(this == &other) [[unlikely]] return *this;
                required = other.required;
                type_restrict = other.type_restrict;
                min_length = other.min_length;
                max_length = other.max_length;
                validates = other.validates;
                if (other.default_value) {
                    default_value.emplace(*other.default_value, validates.get_allocator().resource());
                } else {
                    default_value.reset();
                }
                children = other.children;
                array_subs = other.array_subs;
                is_tuple = other.is_tuple;
                override_if_conflict = other.override_if_conflict;
                enums = other.enums;
                return *this;
            }

            void reset() {
                required = true;
                type_restrict = RNone;
                min_length.set("");
                max_length.set("");
                validates.clear();
                default_value = std::nullopt;
                children.clear();
                array_subs.clear();
                is_tuple = false;
                override_if_conflict = false;
                enums.clear();
            }
        };

        /**
         * @brief Container for tracking validation progress and reporting errors.
         * 
         * @par Original Comments:
         * English: Records errors, operations...
         * Chinese: 记录错误,operations...
         */
        struct ALIB5_API Result {
            bool enable_string_errors;
            bool enable_missing;
            bool success;
            std::pmr::vector<std::pmr::string> recorded_errors;
            
            std::pmr::unordered_set<
                std::pmr::string,
                detail::TransparentStringHash,
                detail::TransparentStringEqual    
            > missings;

            Result(std::pmr::memory_resource* __a = ALIB5_DEFAULT_MEMORY_RESOURCE)
            : recorded_errors(__a), missings(__a) {
                reset();
                enable_string_errors = true;
                enable_missing = true;
            }

            void reset() {
                // Deliberately preserves enable_string_errors / enable_missing caller flags.
                success = true;
                recorded_errors.clear();
                missings.clear();
            }

            /**
             * @brief Formats and logs a validation error.
             */
            template<class... Args> 
            void record_error(std::string_view fmt, Args&&... args) {
                if(enable_string_errors) {
                    auto& str = recorded_errors.emplace_back(
                        std::pmr::string(recorded_errors.get_allocator())
                    );
                    std::vformat_to(
                        std::back_inserter(str),
                        fmt,
                        std::make_format_args(args...)
                    );
                }
                success = false;
            }

            /**
             * @brief Records a missing validation method hook.
             */
            void missing_validate(std::string_view m) {
                if(enable_missing) missings.emplace(m);
            }

            /**
             * @brief 把校验诊断写入任意可追加的目标（日志流 / pmr::string 等）
             * @note 容器直接走 std::format 的 range 格式化，直接写入目标缓冲，无中间分配
             * 
             * \par Original Comment
             * English: Write validation diagnostics into any appendable target (log stream / pmr::string).
             * Chinese: 把校验诊断写入任意可追加的目标（日志流 / pmr::string 等）
             */
            template<class Target>
            void write_to_log(Target& target) const {
                std::format_to(
                    std::back_inserter(target),
                    "Validator::Result(success={}, errors={}, missing={})",
                    success, recorded_errors, missings
                );
            }
        };

        /**
         * @brief Custom validation callback signature. / 自定义校验回调函数签名。
         * @param node Target AData node (mutable, may be normalized in-place). / 目标 AData 节点（可原位修改）。
         * @param args Argument strings parsed from `VALIDATE method ( args... )`. / 从规则串解析出的参数列表。
         * @return true if valid, false otherwise. / 校验通过返回 true，否则返回 false。
         */
        using ValidateMethod = std::function<bool(dadata_t& node, std::pmr::vector<std::pmr::string>& args)>;

        Node root;                                                  ///< Root node of the compiled schema tree. / 编译后的 Schema 树根节点。
        str::StringPool<std::pmr::string> activated_validates_str_pool; ///< Interned string pool for validation method names. / 校验方法名字符串常量池。
        std::pmr::unordered_map<std::string_view, ValidateMethod> validates; ///< Registered custom validation hooks keyed by interned name. / 已注册的自定义校验钩子映射表。
        std::pmr::memory_resource* allocator;                       ///< PMR memory resource backing this validator. / 支撑本校验器的 PMR 内存资源。

        /**
         * @brief Construct an empty Validator bound to @p __a. / 构造绑定到指定内存资源的空校验器。
         * @param __a PMR memory resource. / PMR 内存资源。
         */
        Validator(std::pmr::memory_resource* __a = ALIB5_DEFAULT_MEMORY_RESOURCE)
        : root(__a), activated_validates_str_pool(__a), validates(__a), allocator(__a) {}

        /**
         * @brief Construct and immediately compile a schema from @p d. / 构造并立即从 @p d 编译 Schema。
         * @param d Source AData schema document. / 源 AData Schema 文档。
         * @param __a PMR memory resource. / PMR 内存资源。
         */
        Validator(const dadata_t& d, std::pmr::memory_resource* __a = ALIB5_DEFAULT_MEMORY_RESOURCE)
        : root(__a), activated_validates_str_pool(__a), validates(__a), allocator(__a) {
            from_adata(d);
        }

        /// @brief Allocator-extended copy constructor (rebinds interned Validate method views). / 带 PMR 分配器的拷贝构造（重绑定方法名字符串池视图）。
        Validator(const Validator& other, std::pmr::memory_resource* __a)
        : root(other.root, __a)
        , activated_validates_str_pool(__a)
        , validates(__a)
        , allocator(__a) {
            rebind_pool(root);
            for (const auto& [name, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(name), fn);
            }
        }

        /// @brief Copy constructor preserving @p other's allocator. / 拷贝构造函数（沿用 @p other 的分配器）。
        Validator(const Validator& other)
        : Validator(other, other.allocator) {}

        /// @brief Move constructor. / 移动构造函数。
        Validator(Validator&& other) ALIB5_NOEXCEPT
        : root(std::move(other.root))
        , activated_validates_str_pool(std::move(other.activated_validates_str_pool))
        , validates(std::move(other.validates))
        , allocator(other.allocator) {}

        /// @brief Allocator-extended move constructor (rebinds interned Validate method views). / 带 PMR 分配器的移动构造（重绑定字符串池视图）。
        Validator(Validator&& other, std::pmr::memory_resource* __a)
        : root(std::move(other.root), __a)
        , activated_validates_str_pool(__a)
        , validates(__a)
        , allocator(__a) {
            rebind_pool(root);
            for (auto& [name, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(name), std::move(fn));
            }
        }

        /// @brief Copy assignment keeping this Validator's PMR allocator. / 拷贝赋值运算符（保留目标端 PMR 分配器）。
        Validator& operator=(const Validator& other) {
            if (this == &other) return *this;
            root = Node(other.root, allocator);
            activated_validates_str_pool = str::StringPool<std::pmr::string>(allocator);
            validates.clear();
            rebind_pool(root);
            for (const auto& [name, fn] : other.validates) {
                validates.emplace(activated_validates_str_pool.get(name), fn);
            }
            return *this;
        }

        /// @brief Move assignment; moves directly when allocators match, otherwise rebinds into @c allocator. / 移动赋值运算符（同分配器直接移动，否则按本对象分配器重绑定）。
        Validator& operator=(Validator&& other) ALIB5_NOEXCEPT {
            if (this == &other) return *this;
            if (allocator == other.allocator) {
                root = std::move(other.root);
                activated_validates_str_pool = std::move(other.activated_validates_str_pool);
                validates = std::move(other.validates);
            } else {
                root = Node(std::move(other.root), allocator);
                activated_validates_str_pool = str::StringPool<std::pmr::string>(allocator);
                validates.clear();
                rebind_pool(root);
                for (auto& [name, fn] : other.validates) {
                    validates.emplace(activated_validates_str_pool.get(name), std::move(fn));
                }
            }
            return *this;
        }

    private:
        void rebind_pool(Node& n) {
            for (auto& v : n.validates) {
                v.method = activated_validates_str_pool.get(v.method);
            }
            for (auto& sub : n.array_subs) rebind_pool(sub);
            for (auto& [_, child] : n.children) rebind_pool(child);
        }

    public:

        /**
         * @brief Registers a custom validation function hook. / 注册自定义校验钩子函数。
         * @param name Method name referenced by `VALIDATE <name>` in the DSL. / DSL 中 `VALIDATE <name>` 引用的方法名。
         * @param method Validation callback. / 校验回调。
         * @return Reference to the stored ValidateMethod entry. / 已存储的回调引用。
         * 
         * @par Original Comments:
         * English: Processes validation schemes.
         * Chinese: 处理校验方案
         */
        ValidateMethod& emplace_validate_method(std::string_view name, ValidateMethod method) {
            return validates.emplace(activated_validates_str_pool.get(name), method).first->second;
        }

        /**
         * @brief Parses schema rules from a standard AData document. / 从标准 AData 文档解析并编译 Schema 规则。
         * 
         * @param doc The reference AData tree holding the schema definition. / 包含 Schema 定义的源 AData 树。
         * @return std::pmr::string Any parse errors (empty string means parsing succeeded). / 解析错误信息（空串表示成功）。
         * 
         * @par Original Comments:
         * English: Returns error information. If the length is 0, it means there is no error information.
         * Chinese: 返回错误信息,如果length为0表示没有错误信息
         */
        std::pmr::string ALIB5_API from_adata(const dadata_t& doc);
        
        /**
         * @brief Executes the validation of a target AData node using the loaded schema. / 使用已加载的 Schema 校验目标 AData 节点。
         * 
         * @param doc The AData node to be checked (may be mutated by default-value injection, conflict override, or custom validators). / 待校验的 AData 节点（可能因默认值注入、冲突覆盖或自定义校验器而被原位修改）。
         * @param result Storage payload to gather detailed outcomes and errors. / 用于收集详细结果与错误的载体。
         * @param ignore_missing When true, skips missing required/default-value checks (useful for C++ struct mapping where constructor defaults apply). / 为 true 时跳过缺失键检查（适用于 C++ 结构体反射默认值兜底场景）。
         * @return true If validation succeeds entirely. / 全部规则通过返回 true。
         * @return false If any validation rule fails. / 存在任一校验失败返回 false。
         * 
         * @par Original Comments:
         * English: Performs validation, returns false if fails. `ignore_missing` is suitable for C++ class validation, eliminating the need to rewrite classes & mappings, utilizing C++ constructor default value logic.
         * Chinese: 进行校验, returns false if fails. ignore_missing 适用于C++类校验，从而不需要重新写类&映射，利用了C++构造函数默认值逻辑
         */
        bool ALIB5_API validate(dadata_t& doc, Result& result, bool ignore_missing = false);

        /**
         * @brief Helper wrapper that executes validation and returns a new Result backed by this Validator's allocator. / 便捷重载：执行校验并返回使用本 Validator 分配器的 Result。
         * @param doc The AData node to be checked. / 待校验的 AData 节点。
         * @param ignore_missing Whether to skip missing-key checks. / 是否忽略缺失键检查。
         * @return Result Validation result bound to `this->allocator`. / 绑定到当前分配器的校验结果。
         * @note alib6 parity: the Result is built with this Validator's allocator.
         * 旧实现用默认 memory resource 构造 Result，绕过了调用方注入的分配器，
         * 让 PMR 隔离场景把错误字符串漏到全局堆上。
         */
        inline Result validate(dadata_t& doc, bool ignore_missing = false) {
            Result r(allocator);
            validate(doc, r, ignore_missing);
            return r;
        } 
    };

    namespace debug {
        /**
         * @brief Recursively prints out the structure of a Validator Node to stdout for debugging purposes. / 递归打印 Validator Node 树结构至标准输出用于调试。
         * @param node Schema node to inspect. / 待打印的规则节点。
         * @param depth Current indentation depth. / 当前缩进深度。
         * @param label Display label for the current node (defaults to `[ROOT]` when empty). / 当前节点标签（为空时显示 `[ROOT]`）。
         */
        void ALIB5_API print_validator(const Validator::Node& node, int depth = 0, const std::string& label = "");
    }

    using dvalidator_t = Validator;                ///< Alias for Validator. / Validator 类型别名。
    using dvalinode_t = Validator::Node;           ///< Alias for Validator::Node. / Validator::Node 类型别名。
    using drestriction_t = Validator::Node::TypeRestrict; ///< Alias for TypeRestrict enum. / 类型约束枚举别名。
    using dresult_t = Validator::Result;           ///< Alias for Validator::Result. / Validator::Result 类型别名。

} // namespace alib5

namespace std {
    /**
     * @brief Validator::Result 的 std::format 支持 (经 write_to_log 渲染诊断文本)
     */
    template<>
    struct formatter<alib5::Validator::Result> : formatter<string_view> {
        auto format(const alib5::Validator::Result& result, format_context& ctx) const {
            std::pmr::string rendered;
            result.write_to_log(rendered);
            return formatter<string_view>::format(rendered, ctx);
        }
    };
}

#endif