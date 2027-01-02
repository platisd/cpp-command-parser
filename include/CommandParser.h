#pragma once

#include <algorithm>
#include <cassert>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace details {
// Adapted from
// https://github.com/heavyeyelid/virthttp/blob/master/include/virt_wrap/utility.hpp#L42-L46
template <typename T, typename V, size_t... I>
constexpr void tupleVisitImpl(T&& t, V&& v, std::index_sequence<I...>)
{
    (..., v(std::get<I>(t)));
}

template <typename T, typename V>
constexpr void visitTuple(T&& t, V&& v)
{
    tupleVisitImpl(
        std::forward<T>(t),
        std::forward<V>(v),
        std::make_index_sequence<std::tuple_size_v<std::decay_t<T>>>());
}

template <typename T, typename Valid = void>
struct isOptional : std::false_type {
};

template <typename T>
struct isOptional<std::optional<T>> : std::true_type {
};

template <typename T, typename Valid = void>
struct isVector : std::false_type {
};

template <typename T>
struct isVector<std::vector<T>> : std::true_type {
};

template <typename T, typename Valid = void>
struct isAllowedCustomType : std::false_type {
};

template <typename T>
struct isAllowedCustomType<
    T,
    std::enable_if_t<std::is_default_constructible_v<T> && std::is_constructible_v<T, std::string>>> : std::true_type {
};

template <typename T>
struct isAllowedType : isAllowedCustomType<T> {
};

template <typename... Ts>
struct isAllowedType<std::tuple<Ts...>> : std::conjunction<isAllowedType<Ts>...> {
};

template <>
struct isAllowedType<std::string> : std::true_type {
};

template <>
struct isAllowedType<int> : std::true_type {
};

template <>
struct isAllowedType<long> : std::true_type {
};

template <>
struct isAllowedType<long long> : std::true_type {
};

template <>
struct isAllowedType<unsigned long> : std::true_type {
};

template <>
struct isAllowedType<unsigned long long> : std::true_type {
};

template <>
struct isAllowedType<float> : std::true_type {
};

template <>
struct isAllowedType<double> : std::true_type {
};

template <>
struct isAllowedType<long double> : std::true_type {
};

template <>
struct isAllowedType<bool> : std::true_type {
};

template <typename T>
struct isAllowedType<std::vector<T>> : isAllowedType<T> {
};

template <typename T>
struct isAllowedType<std::optional<T>> : isAllowedType<T> {
};

// Adapted from cppreference:
// https://en.cppreference.com/w/cpp/algorithm/is_partitioned
template <class InputIt, class UnaryPredicate>
constexpr bool isPartitioned(InputIt first, InputIt last, UnaryPredicate p)
{
    for (; first != last; ++first) {
        if (!p(*first)) {
            break;
        }
    }
    for (; first != last; ++first) {
        if (p(*first)) {
            return false;
        }
    }
    return true;
}

// constexpr std::count since it's not available in C++17
// Adapted from: https://en.cppreference.com/w/cpp/algorithm/count
template <class InputIt, class T>
constexpr auto count(InputIt first, InputIt last, const T& value)
{
    typename std::iterator_traits<InputIt>::difference_type n = 0;
    for (; first != last; ++first) {
        if (*first == value) {
            ++n;
        }
    }
    return n;
}

template <class... Ts>
class ArrayWrapper
{
public:
    explicit constexpr ArrayWrapper(Ts... ts)
        : data_ { ts... }
    {
    }

    using value_type = std::tuple_element_t<0, std::tuple<Ts...>>;

    [[nodiscard]] constexpr const value_type* begin() const { return static_cast<const value_type*>(data_); }

    [[nodiscard]] constexpr const value_type* end() const
    {
        return static_cast<const value_type*>(data_) + sizeof...(Ts);
    }

private:
    value_type data_[sizeof...(Ts)];
};

/// @brief Check that arguments which are mandatory are always expected before optional ones
template <class... Types>
constexpr bool hasNoPrecedingOptionalArguments()
{
    // TODO(dimitris): Remove ArrayWrapper and replace with constexpr std::array<bool, sizeof...(Types)>
    //  once we can use a newer clang version, since clang-8 does not think std::array is a literal type
    constexpr ArrayWrapper r { !isOptional<Types>::value && !isVector<Types>::value... };
    return isPartitioned(r.begin(), r.end(), [](auto v) { return v; });
}

/// @brief Check that if we have vector arguments they are always the last ones
template <class... Types>
constexpr bool hasNoPrecedingVector()
{
    constexpr ArrayWrapper r { !isVector<Types>::value... };
    return isPartitioned(r.begin(), r.end(), [](auto v) { return v; });
}

template <class... Types>
constexpr bool doesNotContainBothOptionalAndVector()
{
    constexpr ArrayWrapper optionals { isOptional<Types>::value... };
    constexpr auto optionalArguments = count(optionals.begin(), optionals.end(), true);
    constexpr ArrayWrapper vectors { isVector<Types>::value... };
    constexpr auto vectorArguments = count(vectors.begin(), vectors.end(), true);

    return optionalArguments == 0 || vectorArguments == 0;
}

template <class... Types>
constexpr bool containsAtMostOneVector()
{
    constexpr ArrayWrapper vectors { isVector<Types>::value... };

    return count(vectors.begin(), vectors.end(), true) <= 1;
}

constexpr void removeAllLeading(std::string_view& view, char charToRemove)
{
    view.remove_prefix(std::min(view.find_first_not_of(charToRemove), view.size()));
}

constexpr bool isAnOption(std::string_view argument)
{
    // Too small to be an option
    if (argument.size() < 2) {
        return false;
    }
    // It's a negative number
    if (argument[0] == '-' && std::isdigit(argument[1], std::locale::classic())) {
        return false;
    }
    // Does not start with one or two dashes
    const auto startsWithSingleDash = argument[0] == '-';
    const auto startsWithDoubleDash = argument[0] == '-' && argument[1] == '-';
    if (!startsWithSingleDash && !startsWithDoubleDash) {
        return false;
    }
    // Contains spaces before '=' (option values after '=' may contain spaces)
    const auto namePart = argument.substr(0, argument.find('='));
    if (namePart.find(' ') != std::string_view::npos) {
        return false;
    }
    // If we start with two dashes, then there should be at least one more character
    if (startsWithDoubleDash && argument.size() < 3) {
        return false;
    }
    // If we start with two dashes, then the following character should be alphanumeric
    if (startsWithDoubleDash && !std::isalnum(argument[2], std::locale::classic())) {
        return false;
    }

    return true;
}

template <typename T, typename Tuple>
struct typeInTuple;

template <typename T, typename... Types>
struct typeInTuple<T, std::tuple<Types...>> : std::disjunction<std::is_same<T, Types>...> {
};

template <typename T>
[[nodiscard]] const void* optionTypeId() noexcept
{
    static const char tag = 0;
    return &tag;
}

template <typename T>
class CommandParserOption
{
public:
    static_assert(!isVector<T>::value, "CommandParserOption cannot be a vector");
    static_assert(!isOptional<T>::value, "CommandParserOption cannot be an optional");
    static_assert(isAllowedType<T>::value, "Option type must be one of the supported argument types");

    explicit CommandParserOption(std::string name)
        : name_ { std::move(name) }
    {
    }

    [[nodiscard]] const std::string& name() const { return name_; }

    using Type = T;

private:
    std::string name_;
};

template <typename CommandTypes, typename SubcommandsTypes = std::tuple<>>
class UnparsedCommandImpl
{
public:
    static_assert(
        // CommandTypes is a tuple, get all elements from it and pass them to hasNoPrecedingOptionalArguments
        hasNoPrecedingOptionalArguments<CommandTypes>(),
        "All optional arguments must be placed in the end of the argument list");
    static_assert(
        isAllowedType<CommandTypes>(),
        "All arguments must be one of the following: "
        "bool, int, long, long long, unsigned long, unsigned long long, float, double, long double, std::string "
        "or any type that is "
        "default constructible and constructible from a std::string"
        "along with their std::optional and std::vector variants");
    static_assert(
        hasNoPrecedingVector<CommandTypes>(),
        "All vector arguments must be placed in the end of the argument list");
    static_assert(containsAtMostOneVector<CommandTypes>(), "At most one vector argument is allowed");
    static_assert(
        doesNotContainBothOptionalAndVector<CommandTypes>(),
        "Cannot expect both std::optional and std::vector arguments");

    /**
     * @brief Default constructor to be used internally, users should use the normal constructor
     * @warning This constructor is only to be used internally
     */
    UnparsedCommandImpl() = default;

    /**
     * @brief Construct an unparsed command
     * @param id The command "ID" (e.g. "help")
     * @param aliases The command aliases (e.g. "h")
     * @param description
     * @param usage How to use the command (e.g. "help [command]")
     * @param options The command options
     * @param subcommands The subcommands for this command
     * @warning Users should probably use the helper function `UnparsedCommand::create`
     */
    UnparsedCommandImpl(
        std::string id,
        std::unordered_set<std::string> aliases,
        std::string description,
        std::string usage,
        std::unordered_set<std::string> options,
        SubcommandsTypes subcommands = {},
        std::unordered_map<std::string, const void*> valuedOptions = {})
        : id_ { std::move(id) }
        , aliases_ { std::move(aliases) }
        , description_ { std::move(description) }
        , usage_ { std::move(usage) }
        , options_ { std::move(options) }
        , valuedOptions_ { std::move(valuedOptions) }
        , subcommands_ { std::move(subcommands) }
    {
        for (const auto& option : options_) {
            if (option.size() == 1) {
                shortOptions_.emplace(option);
            }
        }
    }

    /**
     * @brief Get the maximum expected number of arguments for this command
     *        If arguments is just void then return 0 otherwise return the size of arguments
     * @return The number of arguments
     * @warning This function is mostly to be used internally
     */
    constexpr std::size_t getMaxArgCount() const
    {
        bool hasVectorArgument { false };
        visitTuple(CommandTypes {}, [&hasVectorArgument](auto&& arg) {
            using Type = std::decay_t<decltype(arg)>;
            hasVectorArgument |= isVector<Type>::value;
        });
        if (hasVectorArgument) {
            return std::numeric_limits<std::size_t>::max();
        }
        return std::tuple_size_v<CommandTypes>;
    }

    /**
     * @brief Get the minimum expected number of arguments for this command
     * @return the number of arguments
     * @warning This function is mostly to be used internally
     */
    constexpr std::size_t getRequiredArgCount() const
    {
        std::size_t requiredArguments {};
        visitTuple(CommandTypes {}, [&requiredArguments](auto&& arg) {
            using Type = std::decay_t<decltype(arg)>;
            if (!isVector<Type>::value && !isOptional<Type>::value) {
                ++requiredArguments;
            }
        });

        return requiredArguments;
    }

    using ArgumentsType = CommandTypes;

    /**
     * @brief Get the command ID
     * @return The command ID
     */
    [[nodiscard]] std::string_view id() const { return id_; };

    /**
     * @brief Check if the supplied command ID matches the ID or the aliases of this command
     * @param command
     * @return true if the command ID matches the ID or the aliases, false otherwise
     */
    bool matches(const std::string& command) const { return command == id_ || aliases_.count(command) > 0; }

    /**
     * @brief Get the command description
     * @return The command description
     */
    const std::string& usage() const { return usage_; };

    /**
     * @brief Get the command usage
     * @return The command usage
     */
    const std::string& description() const { return description_; };

    /**
     * @brief Get all the command options
     * @return The command options
     * @warning This function is to be used mostly internally
     */
    const std::unordered_set<std::string>& options() const { return options_; };

    /**
     * @brief Get the command short options
     * @return The command short options
     * @warning This function is to be used mostly internally
     */
    const std::unordered_set<std::string>& shortOptions() const { return shortOptions_; };

    /**
     * @brief Get the command options that expect a value
     * @return The command valued options
     * @warning This function is to be used mostly internally
     */
    const std::unordered_map<std::string, const void*>& valuedOptions() const { return valuedOptions_; };

    /**
     * @brief Get the subcommands for this command
     * @return The subcommands tuple
     * @warning This function is to be used mostly internally
     */
    const SubcommandsTypes& subcommands() const { return subcommands_; };

    /**
     * @brief Check if this command has subcommands
     * @return true if this command has subcommands, false otherwise
     */
    static constexpr bool hasSubcommands() { return std::tuple_size_v<SubcommandsTypes> > 0; }

    using SubcommandsType = SubcommandsTypes;

    /**
     * @brief Construct a new command with the specified argument types
     * @tparam T The argument types
     * @return A new command with the specified argument types added to any existing ones
     */
    template <typename... T>
    auto withArgs() const
    {
        static_assert(
            std::tuple_size_v<SubcommandsTypes> == 0,
            "Cannot add arguments to a command that has subcommands. "
            "Use arguments on the subcommands instead or create a new (sub)command.");
        using ConcatinatedTypes = decltype(std::tuple_cat(std::declval<CommandTypes>(), std::tuple<T...> {}));
        return UnparsedCommandImpl<ConcatinatedTypes, SubcommandsTypes> { id_,      aliases_,     description_,  usage_,
                                                                          options_, subcommands_, valuedOptions_ };
    }

    /**
     * @brief Construct a new command with the specified options
     * @return A new command with the additional options
     */
    UnparsedCommandImpl<CommandTypes, SubcommandsTypes>
    withOptions(const std::unordered_set<std::string>& options) const
    {
        // Be forgiving to the user misunderstanding the API usage and strip any leading dashes
        std::unordered_set<std::string> sanitizedOptions(options.size());
        for (const auto& option : options) {
            auto view = std::string_view { option };
            removeAllLeading(view, '-');
            sanitizedOptions.emplace(view);
        }
        sanitizedOptions.insert(options_.begin(), options_.end());
        return UnparsedCommandImpl<CommandTypes, SubcommandsTypes> {
            id_, aliases_, description_, usage_, std::move(sanitizedOptions), subcommands_, valuedOptions_
        };
    }

    /**
     * @brief Construct a new command with an additional typed option that expects a value
     * @tparam OptionType The value type expected for the option
     * @param option Option descriptor created with CommandParser literals (e.g. "count"_i)
     * @return A new command with the additional typed option
     */
    template <typename OptionType>
    UnparsedCommandImpl<CommandTypes, SubcommandsTypes> withOption(const CommandParserOption<OptionType>& option) const
    {
        auto view = std::string_view { option.name() };
        removeAllLeading(view, '-');
        auto updatedValuedOptions = valuedOptions_;
        updatedValuedOptions[std::string { view }] = details::optionTypeId<std::decay_t<OptionType>>();
        return UnparsedCommandImpl<CommandTypes, SubcommandsTypes> {
            id_, aliases_, description_, usage_, options_, subcommands_, std::move(updatedValuedOptions)
        };
    }

    /**
     * @brief Construct a new command with the specified ID aliases
     * @return A new command with the additional IDs
     */
    UnparsedCommandImpl<CommandTypes, SubcommandsTypes> withAliases(std::unordered_set<std::string> aliases) const
    {
        aliases.insert(aliases_.begin(), aliases_.end());
        return UnparsedCommandImpl<CommandTypes, SubcommandsTypes> { id_,           std::move(aliases), description_,
                                                                     usage_,        options_,           subcommands_,
                                                                     valuedOptions_ };
    }

    /**
     * @brief Construct a new command with the specified subcommands
     * @tparam Subcommands The subcommand types
     * @param subcommands The subcommands
     * @return A new command with the specified subcommands
     */
    template <typename... Subcommands>
    auto withSubcommands(Subcommands... subcommands) const
    {
        static_assert(
            std::tuple_size_v<CommandTypes> == 0,
            "Cannot add subcommands to a command that has arguments. "
            "Use arguments on the subcommands instead or create a new (sub)command.");
        using NewSubcommandsTypes = std::tuple<Subcommands...>;
        return UnparsedCommandImpl<CommandTypes, NewSubcommandsTypes> {
            id_, aliases_, description_, usage_, options_, std::make_tuple(subcommands...), valuedOptions_
        };
    }

private:
    std::string id_ {};
    std::unordered_set<std::string> aliases_ {};
    std::string description_ {};
    std::string usage_ {};
    std::unordered_set<std::string> options_ {};
    std::unordered_set<std::string> shortOptions_ {};
    std::unordered_map<std::string, const void*> valuedOptions_ {};
    SubcommandsTypes subcommands_ {};
};

// Type alias for subcommands type extraction
template <typename T>
struct subCommandsOf {
    using type = std::tuple<>;
};

template <typename A, typename S>
struct subCommandsOf<UnparsedCommandImpl<A, S>> {
    using type = S;
};

// Helper to concatenate all subcommands from a tuple of commands
template <typename CommandsTuple>
struct AllsubCommandsOf;

template <typename... Commands>
struct AllsubCommandsOf<std::tuple<Commands...>> {
    using type = decltype(std::tuple_cat(std::declval<typename subCommandsOf<Commands>::type>()...));
};

/**
 * @brief Given a tuple of UnparsedCommandImpl
 * create a tuple of UnparsedCommandImpl::ArgumentsType
 * @tparam T
 * @return A tuple of tuples with the argument types
 */
template <typename... T>
constexpr auto transformUnparsedArgumentsType(std::tuple<T...>)
{
    return std::tuple<typename T::ArgumentsType...> {};
}
} // namespace details

template <typename T>
class ParsedCommandImpl
{
public:
    /**
     * @brief Constructs a parsed command
     * @param argc The argument count
     * @param argv The argument values
     * @param commands A tuple with the unparsed commands
     * @param indentLevel The indentation level for help prompt (used internally for subcommands)
     * @warning Users should probably use the helper function `UnparsedCommand::parse`
     */
    ParsedCommandImpl(int argc, char* argv[], const T& commands, std::size_t indentLevel = 0)
        : argc_ { argc }
        , argv_ { argv }
        , indentLevel_ { indentLevel }
        , helpPrompt_ { createHelpPrompt(commands) }
    {
        if (argc < 2) {
            std::cerr << "No command passed" << std::endl;
            return;
        }
        const std::string commandId { argv[1] };

        // Find if the commandId exists in the supplied commands
        bool commandFound {};
        bool commandHasCorrectArguments {};
        details::visitTuple(
            commands,
            [&commandId, &commandFound, &commandHasCorrectArguments, argc, argv, this, index = 0U](
                auto&& command) mutable {
                if (command.matches(commandId)) {
                    commandFound = true;
                    const auto& availableValuedOptions = command.valuedOptions();
                    std::vector<std::string> unparsedArgs {};
                    std::vector<std::string> unparsedOptions {};
                    std::unordered_map<std::string, std::string> rawOptionValues {};
                    int parsedSubcommandArgIndex = argc;
                    for (int i = 2; i < argc; ++i) {
                        std::string_view argument { argv[i] };
                        if constexpr (std::decay_t<decltype(command)>::hasSubcommands()) {
                            bool isSubcommand { false };
                            const std::string argumentStr { argument };
                            details::visitTuple(
                                command.subcommands(),
                                [&isSubcommand, &argumentStr](auto&& subcommand) {
                                    if (subcommand.matches(argumentStr)) {
                                        isSubcommand = true;
                                    }
                                });
                            if (isSubcommand) {
                                parsedSubcommandArgIndex = i;
                                break;
                            }
                        }
                        if (details::isAnOption(argument)) {
                            details::removeAllLeading(argument, '-');
                            const auto equalsPos = argument.find('=');
                            if (equalsPos != std::string_view::npos) {
                                const auto name = std::string { argument.substr(0, equalsPos) };
                                if (availableValuedOptions.find(name) != availableValuedOptions.end()) {
                                    rawOptionValues[name] = std::string { argument.substr(equalsPos + 1) };
                                } else {
                                    unparsedOptions.emplace_back(argument);
                                }
                            } else if (
                                availableValuedOptions.find(std::string { argument }) != availableValuedOptions.end()) {
                                const auto name = std::string { argument };
                                if (i + 1 < argc && !details::isAnOption(std::string_view { argv[i + 1] })) {
                                    rawOptionValues[name] = std::string { argv[++i] };
                                } else {
                                    std::cerr << "Missing value for option: " << name << std::endl;
                                }
                            } else {
                                unparsedOptions.emplace_back(argument);
                            }
                        } else {
                            if constexpr (std::decay_t<decltype(command)>::hasSubcommands()) {
                                parsedSubcommandArgIndex = i;
                                break;
                            }
                            details::removeAllLeading(argument, '\\');
                            unparsedArgs.emplace_back(argument);
                        }
                    }

                    // Check if command has subcommands - if so, don't check argument count for main command
                    if constexpr (std::decay_t<decltype(command)>::hasSubcommands()) {
                        subcommandArgIndex_ = parsedSubcommandArgIndex;
                        commandHasCorrectArguments = true;
                        commandIndex_ = index;
                        commandId_ = command.id();
                    } else {
                        const auto expectedMaxNumberOfArguments = command.getMaxArgCount();
                        const auto expectedMinNumberOfArguments = command.getRequiredArgCount();
                        if (unparsedArgs.size() < expectedMinNumberOfArguments
                            || unparsedArgs.size() > expectedMaxNumberOfArguments) {
                            std::cerr << "Wrong number of arguments for command: " << commandId << std::endl;
                            std::cerr << command.id() << " " << command.usage() << " " << command.description()
                                      << std::endl;
                            std::cerr << "Expected ";
                            const auto atLeastOrAtMost
                                = unparsedArgs.size() < expectedMinNumberOfArguments ? "at least " : "at most ";
                            std::cerr << atLeastOrAtMost << expectedMaxNumberOfArguments << " arguments, got "
                                      << unparsedArgs.size() << " instead: ";
                            for (const auto& arg : unparsedArgs) {
                                std::cerr << "\"" << arg << "\""
                                          << " ";
                            }
                            std::cerr << std::endl;
                        } else {
                            commandHasCorrectArguments = true;
                            commandIndex_ = index;
                            commandId_ = command.id();
                            // Parse arguments for commands without subcommands
                            details::visitTuple(
                                parsedArguments_,
                                [&unparsedArgs, this, argumentIndex = 0U](auto&& argumentsToParse) mutable {
                                    if (argumentIndex == commandIndex_.value()) {
                                        details::visitTuple(
                                            argumentsToParse,
                                            [&unparsedArgs, this, parsedArgumentIndex = 0U](auto&& arg) mutable {
                                                if (parsedArgumentIndex >= unparsedArgs.size()) {
                                                    // We end up here when we are out of unparsed arguments. This can
                                                    // happen when: We expected an optional argument that was not passed
                                                    // by the user in which case we want to leave the argument in the
                                                    // error state that it is, i.e. nullopt
                                                    return;
                                                }
                                                this->parseArgument(arg, unparsedArgs, parsedArgumentIndex);
                                                ++parsedArgumentIndex;
                                            });
                                    }
                                    ++argumentIndex;
                                });
                        }
                    }
                    // Match options (for both commands with and without subcommands)
                    if (commandHasCorrectArguments) {
                        optionTypes_ = availableValuedOptions;
                        for (const auto& [name, value] : rawOptionValues) {
                            parsedOptions_.emplace(name);
                            parsedOptionValues_[name] = value;
                        }
                        for (const auto& unparsedOption : unparsedOptions) {
                            // Match stand-alone options
                            const auto& availableOptions = command.options();
                            const auto search = availableOptions.find(unparsedOption);
                            if (search != availableOptions.end()) {
                                parsedOptions_.emplace(unparsedOption);
                            } else {
                                // Match compound options (e.g. -abc instead of -a -b -c)
                                const auto allCharactersAreShortOptions
                                    = std::all_of(unparsedOption.begin(), unparsedOption.end(), [&command](auto c) {
                                          return command.shortOptions().find(std::string { c })
                                              != command.shortOptions().end();
                                      });
                                if (allCharactersAreShortOptions) {
                                    for (const auto c : unparsedOption) {
                                        parsedOptions_.emplace(std::string { c });
                                    }
                                } else {
                                    unknownOptions_.emplace(unparsedOption);
                                }
                            }
                        }
                    }
                }
                ++index;
            });

        if (!commandFound) {
            std::cerr << "Unrecognized command: " << commandId << std::endl;
            return;
        }

        if (!commandHasCorrectArguments) {
            return;
        }
    }

    /**
     * @brief Check if the parsed command is the supplied (unparsed) command
     * @tparam CommandType The unparsed command
     * @param command
     * @return Whether the parsed command matches the unparsed command
     */
    template <typename CommandType>
    [[nodiscard]] bool is(const CommandType& command) const
    {
        static_assert(
            details::typeInTuple<CommandType, T>::value,
            "The specified command was not included in the tuple of commands passed when calling "
            "UnparsedCommand::parse");
        return command.id() == commandId_;
    }

    /**
     * @brief Get the parsed arguments for the supplied command
     * @tparam CommandType The unparsed command
     * @param command
     * @return  A command-specific tuple with the parsed arguments
     */
    template <typename CommandType>
    [[nodiscard]] auto getArgs(const CommandType& command) const
    {
        assert((is(command)) && "Command not found"); // NOLINT (cppcoreguidelines-pro-bounds-array-to-pointer-decay)
        static_cast<void>(command); // Avoid unused parameter warning in non-debug builds
        typename CommandType::ArgumentsType argsToReturn {};
        details::visitTuple(parsedArguments_, [&argsToReturn, this, index = 0U](auto&& arg) mutable {
            if (index == commandIndex_.value()) {
                if constexpr (std::is_same_v<std::decay_t<decltype(arg)>, std::decay_t<decltype(argsToReturn)>>) {
                    argsToReturn = arg;
                }
            }
            ++index;
        });

        return argsToReturn;
    }

    /**
     * @brief Check if the supplied option was encountered for the parsed command
     * @param option
     * @return true if the option was encountered, false otherwise
     */
    [[nodiscard]] bool hasOption(const std::string& option) const
    {
        // Let's be forgiving if someone looks for "--option" instead of "option"
        std::string_view view { option };
        details::removeAllLeading(view, '-');
        return parsedOptions_.find(std::string { view }) != parsedOptions_.end();
    }

    /**
     * @brief Get the parsed value for the supplied typed option, if present
     * @tparam OptionType The value type associated with the option descriptor
     * @param option Option descriptor created with CommandParser literals (e.g. "count"_i)
     * @return Parsed option value or std::nullopt if the option was not supplied
     */
    template <typename OptionType>
    [[nodiscard]] std::optional<OptionType> getOption(const details::CommandParserOption<OptionType>& option) const
    {
        std::string_view view { option.name() };
        details::removeAllLeading(view, '-');
        const auto name = std::string { view };
        const auto typeIt = optionTypes_.find(name);
        if (typeIt != optionTypes_.end()) {
            // NOLINTNEXTLINE (cppcoreguidelines-pro-bounds-array-to-pointer-decay)
            assert(
                typeIt->second == details::optionTypeId<std::decay_t<OptionType>>()
                && "Option requested with mismatched type");
        }
        const auto it = parsedOptionValues_.find(name);
        if (it == parsedOptionValues_.end()) {
            return std::nullopt;
        }
        OptionType value {};
        const std::vector<std::string> singleValue { it->second };
        const unsigned int idx = 0U;
        parseArgument(value, singleValue, idx);
        return value;
    }

    /**
     * @brief Get any unknown options encountered during parsing
     * @return A set of unknown options
     */
    [[nodiscard]] std::unordered_set<std::string> getUnknownOptions() const { return unknownOptions_; }

    /**
     * @brief Get the help prompt
     * @return The help prompt
     */
    [[nodiscard]] std::string help() const { return helpPrompt_; }

    /**
     * @brief Get the parsed subcommand for the given command
     * @tparam CommandType The type of command that has subcommands
     * @param command The command whose subcommand to parse
     * @return A ParsedCommandImpl for the subcommands
     * @note The command must have subcommands and must be the matched command
     */
    template <typename CommandType>
    [[nodiscard]] auto getSubcommand(const CommandType& command) const
    {
        static_assert(CommandType::hasSubcommands(), "Command does not have subcommands");
        static_assert(
            details::typeInTuple<CommandType, T>::value,
            "The specified command was not included in the tuple of commands passed when calling "
            "UnparsedCommand::parse");
        // NOLINTNEXTLINE (cppcoreguidelines-pro-bounds-array-to-pointer-decay)
        assert(is(command) && "Can only get subcommand for the matched command");
        using SubcommandsType = typename CommandType::SubcommandsType;
        const auto offset = subcommandArgIndex_ - 1;
        return ParsedCommandImpl<SubcommandsType>(
            argc_ - offset,
            argv_ + offset,
            command.subcommands(),
            indentLevel_ + 1);
    }

    /**
     * @brief Get the command ID
     * @return The command ID
     */
    [[nodiscard]] std::string_view id() const { return commandId_; }

private:
    int argc_ {};
    char** argv_ {};
    int subcommandArgIndex_ { 2 };
    std::size_t indentLevel_ {};
    std::optional<std::size_t> commandIndex_ {};
    using ParsedArgumentsType = decltype(details::transformUnparsedArgumentsType(T {}));
    ParsedArgumentsType parsedArguments_ {};
    std::string commandId_ {};
    std::string helpPrompt_ {};
    std::unordered_set<std::string> parsedOptions_ {};
    std::unordered_map<std::string, const void*> optionTypes_ {};
    std::unordered_map<std::string, std::string> parsedOptionValues_ {};
    std::unordered_set<std::string> unknownOptions_ {};

    /**
     * @brief Create the help prompt by finding the longest command id and usage so the description is nicely aligned
     * @param commands
     */
    std::string createHelpPrompt(const T& commands) const
    {
        std::size_t longestCommandIdAndUsage { 0 };
        details::visitTuple(commands, [&longestCommandIdAndUsage](auto&& command) {
            constexpr std::size_t separatorSize { 1 };
            const auto commandIdAndUsage = command.id().size() + command.usage().size() + separatorSize;
            if (commandIdAndUsage > longestCommandIdAndUsage) {
                longestCommandIdAndUsage = commandIdAndUsage;
            }
        });

        std::stringstream helpPrompt {};
        const std::string indent(indentLevel_ * 4 + 1, ' ');
        details::visitTuple(commands, [&helpPrompt, longestCommandIdAndUsage, &indent](auto&& command) {
            helpPrompt << indent << command.id() << " " << command.usage()
                       << std::string(longestCommandIdAndUsage - (command.id().size() + command.usage().size()), ' ')
                       << command.description() << std::endl;
        });

        return helpPrompt.str();
    }

    template <typename ArgumentType>
    void
    parseArgument(ArgumentType& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = unparsedArgs[index];
    }

    void parseArgument(int& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = std::stoi(unparsedArgs[index]);
    }

    void parseArgument(long& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = std::stol(unparsedArgs[index]);
    }

    void
    parseArgument(long long& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = std::stoll(unparsedArgs[index]);
    }

    void parseArgument(unsigned long& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index)
        const
    {
        argToSet = std::stoul(unparsedArgs[index]);
    }

    void parseArgument(
        unsigned long long& argToSet,
        const std::vector<std::string>& unparsedArgs,
        const unsigned int& index) const
    {
        argToSet = std::stoull(unparsedArgs[index]);
    }

    void parseArgument(float& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = std::stof(unparsedArgs[index]);
    }

    void parseArgument(double& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = std::stod(unparsedArgs[index]);
    }

    void
    parseArgument(long double& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        argToSet = std::stold(unparsedArgs[index]);
    }

    void parseArgument(bool& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index) const
    {
        for (const auto& trueValue : { "true", "yes", "1", "on" }) {
            const auto argumentIsTrueIgnoringCase
                = std::equal(unparsedArgs[index].begin(), unparsedArgs[index].end(), trueValue, [](auto a, auto b) {
                      return std::tolower(a) == std::tolower(b);
                  });
            if (argumentIsTrueIgnoringCase) {
                argToSet = true;
                return;
            }
        }
    }

    template <typename E>
    void
    parseArgument(std::vector<E>& argToSet, const std::vector<std::string>& unparsedArgs, unsigned int& index) const
    {
        while (index < unparsedArgs.size()) {
            E element {};
            parseArgument(element, unparsedArgs, index);
            argToSet.emplace_back(element);
            ++index;
        }
    }

    template <typename E>
    void
    parseArgument(std::optional<E>& argToSet, const std::vector<std::string>& unparsedArgs, const unsigned int& index)
        const
    {
        E element {};
        parseArgument(element, unparsedArgs, index);
        argToSet = element;
    }
};

namespace UnparsedCommand {
/**
 * @brief Helper function to create an unparsed command
 * @param id The command ID (e.g. "add"), i.e. the first argument passed to the binary
 * @param description The command description (e.g. "Add a new item")
 * @param usage The command usage (e.g. "add <item>") including arguments and options
 * @return An unparsed command
 */
[[nodiscard]] inline auto create(const std::string& id, const std::string& description, const std::string& usage = "")
{
    return details::UnparsedCommandImpl<std::tuple<>> { id, {}, description, usage, {} };
}

/**
 * @brief Helper function to parse a command given the supplied CLI arguments and a list of available commands
 * @tparam T A tuple with the available unparsed commands
 * @param argc The number of CLI arguments
 * @param argv The CLI arguments
 * @param unparsedCommands A tuple with the available unparsed commands
 * @return A parsed command
 */
template <typename T>
[[nodiscard]] ParsedCommandImpl<T> parse(int argc, char* argv[], const T& unparsedCommands)
{
    return ParsedCommandImpl<T> { argc, argv, unparsedCommands };
}
} // namespace UnparsedCommand

namespace CommandParser {
inline namespace literals {

[[nodiscard]] inline auto operator""_i(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<int> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_l(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<long> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_ll(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<long long> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_ul(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<unsigned long> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_ull(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<unsigned long long> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_f(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<float> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_d(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<double> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_ld(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<long double> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_b(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<bool> { std::string(optionName, size) };
}

[[nodiscard]] inline auto operator""_s(const char* optionName, std::size_t size)
{
    return details::CommandParserOption<std::string> { std::string(optionName, size) };
}

} // namespace literals
} // namespace CommandParser
