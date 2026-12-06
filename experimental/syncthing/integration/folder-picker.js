/* DISC's TF-card picker uses Syncthing's authenticated directory browser. */
(function () {
    'use strict';

    var root = '/tmp/sdcard';
    var template = [
        '<div class="form-group">',
        '  <button type="button" class="btn btn-default btn-sm" ng-click="toggle()" ng-attr-aria-expanded="{{opened}}">浏览 TF 卡</button>',
        '  <div class="well well-sm" ng-if="opened" style="margin-top: 8px; margin-bottom: 0">',
        '    <p class="text-muted" style="overflow-wrap: anywhere">TF 卡{{path.slice(root.length)}}</p>',
        '    <div ng-if="loading" role="status">正在读取目录…</div>',
        '    <div ng-if="error" class="text-danger" role="alert">读取目录失败。<button type="button" class="btn btn-link btn-sm" ng-click="browse(path)">重试</button></div>',
        '    <div ng-if="!loading && !error && !entries.length">没有子目录</div>',
        '    <div class="list-group" ng-if="entries.length" style="max-height: 12em; overflow-y: auto; margin-bottom: 8px">',
        '      <button type="button" class="list-group-item" ng-repeat="entry in entries track by entry.path" ng-click="browse(entry.path)">',
        '        <i class="fas fa-folder" aria-hidden="true"></i> {{entry.name}}',
        '      </button>',
        '    </div>',
        '    <button type="button" class="btn btn-default btn-sm" ng-if="path !== root" ng-click="up()">上一级</button>',
        '    <button type="button" class="btn btn-primary btn-sm" ng-disabled="loading || error" ng-click="use()">使用此目录</button>',
        '  </div>',
        '</div>'
    ].join('\n');

    angular.module('syncthing.core').directive('discTfPicker', ['$http', function ($http) {
        return {
            restrict: 'E',
            scope: {field: '=folderPathModel'},
            template: template,
            link: function (scope, element) {
                var generation = 0;
                var modal = angular.element(element[0].closest('.modal'));
                scope.root = root;

                scope.browse = function (path) {
                    var request = ++generation;
                    scope.path = path;
                    scope.entries = [];
                    scope.loading = true;
                    scope.error = false;
                    var prefix = path + '/';
                    $http.get('rest/system/browse', {params: {current: prefix}}).then(function (response) {
                        if (request !== generation) return;
                        scope.loading = false;
                        angular.forEach(response.data, function (directory) {
                            if (typeof directory !== 'string' || directory.indexOf(prefix) !== 0) return;
                            var name = directory.slice(prefix.length).replace(/\/+$/, '');
                            if (name && name.charAt(0) !== '.' && name.indexOf('/') === -1) {
                                scope.entries.push({name: name, path: prefix + name});
                            }
                        });
                    }, function () {
                        if (request !== generation) return;
                        scope.loading = false;
                        scope.error = true;
                    });
                };

                scope.up = function () {
                    if (scope.path !== root) scope.browse(scope.path.slice(0, scope.path.lastIndexOf('/')));
                };
                function close() {
                    generation++;
                    scope.opened = false;
                }
                scope.toggle = function () {
                    if (scope.opened) close();
                    else {
                        scope.opened = true;
                        scope.browse(root);
                    }
                };
                scope.use = function () {
                    if (!scope.field || scope.loading || scope.error) return;
                    scope.field.$setViewValue(scope.path);
                    scope.field.$render();
                    close();
                };
                function onHidden() { scope.$evalAsync(close); }
                modal.on('hidden.bs.modal', onHidden);
                scope.$on('$destroy', function () {
                    close();
                    modal.off('hidden.bs.modal', onHidden);
                });
            }
        };
    }]);
})();
